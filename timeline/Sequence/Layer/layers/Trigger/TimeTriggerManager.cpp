/*
  ==============================================================================

	TimeTriggerManager.cpp
	Created: 10 Dec 2016 12:22:48pm
	Author:  Ben

  ==============================================================================
*/

#include "JuceHeader.h"
#include <map>

namespace
{
	// Message-thread side only: the tick names a layer by its number, never by its address.
	struct TickManagerRegistry
	{
		CriticalSection lock;
		std::map<std::uint64_t, TimeTriggerManager*> managers;
	};

	TickManagerRegistry& tickManagerRegistry()
	{
		static TickManagerRegistry registry;
		return registry;
	}

	std::uint64_t tickEdgeTokenInDispatch = 0;   // message thread
}

std::atomic<std::uint64_t> TimeTriggerManager::playbackEvaluationsThreadDriven { 0 };
std::atomic<std::uint64_t> TimeTriggerManager::playbackEvaluationsTickDriven { 0 };
std::atomic<std::uint64_t> TimeTriggerManager::tickSpansStale { 0 };

TimeTriggerManager::TimeTriggerManager(TriggerLayer* _layer, Sequence* _sequence) :
	BaseManager("Triggers"),
	layer(_layer),
	sequence(_sequence),
	tickId(nextSequenceTickId())
{
	hideInEditor = true;

	comparator.compareFunc = &TimeTriggerManager::compareTime;

	itemDataType = "TimeTrigger";

	sequence->addSequenceListener(this);

	auto& registry = tickManagerRegistry();
	const ScopedLock lock(registry.lock);
	registry.managers[tickId] = this;
}

TimeTriggerManager::~TimeTriggerManager()
{
	{
		auto& registry = tickManagerRegistry();
		const ScopedLock lock(registry.lock);
		registry.managers.erase(tickId);
	}

	if (!sequence->isClearing)
		sequence->removeSequenceListener(this);
}

TimeTriggerManager* TimeTriggerManager::findByTickId(std::uint64_t id)
{
	auto& registry = tickManagerRegistry();
	const ScopedLock lock(registry.lock);
	const auto it = registry.managers.find(id);
	return it != registry.managers.end() ? it->second : nullptr;
}

std::uint64_t TimeTriggerManager::getTickEdgeTokenInDispatch() { return tickEdgeTokenInDispatch; }


void TimeTriggerManager::addTriggerAt(float time, float flagY)
{
	addTriggerWith(time, flagY, nullptr);
}

TimeTrigger* TimeTriggerManager::addTriggerWith(float time, float flagY, const std::function<void(TimeTrigger&)>& prepare)
{
	TimeTrigger* t = createItem();
	t->time->setValue(time);
	t->flagY->setValue(flagY);
	t->giveLength(TimeTrigger::newLength);
	if (prepare != nullptr) prepare(*t);   // before the add: the undoable add keeps the data it has now
	BaseManager::addItem(t);
	if (prepare != nullptr) t->selectThis();
	return t;
}

void TimeTriggerManager::addItemInternal(TimeTrigger* t, var data)
{
	putOnFrames(t);
	indexTrigger(t);
	if (items.getLast() != t && !isManipulatingMultipleItems) refreshBoundaryOrder();
}

void TimeTriggerManager::addItemsInternal(Array<TimeTrigger*> items, var data)
{
	{
		const ScopedValueSetter<bool> suspended(tickListSuspended, true);
		for (auto& t : items) { putOnFrames(t); indexTrigger(t); }
	}
	publishTickList();
}

Array<TimeTrigger*> TimeTriggerManager::addItemsFromClipboard(bool showWarning)
{
	Array<TimeTrigger*> triggers = BaseManager::addItemsFromClipboard(showWarning);
	if (triggers.isEmpty()) return triggers;
	if (triggers[0] == nullptr) return Array<TimeTrigger*>();

	float minTime = triggers[0]->time->floatValue();
	for (auto& tt : triggers)
	{
		if (tt->time->floatValue() < minTime)
		{
			minTime = tt->time->floatValue();
		}
	}

	float diffTime = sequence->currentTime->floatValue() - minTime;
	for (auto& tt : triggers) tt->time->setValue(tt->time->floatValue() + diffTime);

	reorderItems();

	return triggers;
}

bool TimeTriggerManager::canAddItemOfType(const String& typeToCheck)
{
	return typeToCheck == itemDataType || typeToCheck == "Action";
}

TimeTrigger* TimeTriggerManager::getPrevTrigger(float time, bool includeCurrentTime)
{
	for (int i = items.size() - 1; i >= 0; i--)
	{
		TimeTrigger* tt = items[i];
		if (tt->time->floatValue() < time || (tt->time->floatValue() == time && includeCurrentTime)) return tt;
	}
	return nullptr;
}

TimeTrigger* TimeTriggerManager::getNextTrigger(float time, bool includeCurrentTime)
{
	for (auto& tt : items)
	{
		if (tt->time->floatValue() > time || (tt->time->floatValue() == time && includeCurrentTime)) return tt;
	}
	return nullptr;
}

Array<TimeTrigger*> TimeTriggerManager::getTriggersInTimespan(float startTime, float endTime, bool includeAlreadyTriggered)
{
	Array<TimeTrigger*> result;
	for (auto& tt : items)
	{
		if (tt->time->floatValue() >= startTime && tt->time->floatValue() <= endTime && (includeAlreadyTriggered || !tt->isTriggered->boolValue()))
		{
			result.add(tt);
		}
	}
	return result;
}

Array<UndoableAction*> TimeTriggerManager::getMoveKeysBy(float start, float offset)
{
	Array<UndoableAction*> actions;
	Array<TimeTrigger*> triggers = getTriggersInTimespan(start, sequence->totalTime->floatValue());
	for (auto& t : triggers) actions.add(t->time->setUndoableValue(t->time->floatValue(), t->time->floatValue() + offset, true));
	return actions;
}

Array<UndoableAction*> TimeTriggerManager::getRemoveTimespan(float start, float end)
{
	Array<UndoableAction*> actions;
	Array<TimeTrigger*> triggers = getTriggersInTimespan(start, end);
	actions.addArray(getRemoveItemsUndoableAction(triggers));
	actions.addArray(getMoveKeysBy(end, start - end));
	return actions;
}


void TimeTriggerManager::removeItemInternal(TimeTrigger* trigger)
{
    ++dispatchRevision;
    auto it = indexedTriggers.find(trigger);
    if (it != indexedTriggers.end())
    {
        boundaries.erase(it->second.start);
        if (it->second.hasEnd) boundaries.erase(it->second.end);
        indexedTriggers.erase(it);
    }
    activeDurations.erase(trigger);
    durationTriggers.erase(trigger);
    pointsAtCursor.erase(trigger);
    tickTriggersById.erase(trigger->tickId);
    publishTickList();
}

void TimeTriggerManager::reconcileTrigger(TimeTrigger* trigger, double current)
{
    if (trigger->length->floatValue() <= 0) { activeDurations.erase(trigger); return; }
    const bool active = current >= getStartTime(trigger) && current < getEndTime(trigger);
    if (active) activeDurations.insert(trigger); else activeDurations.erase(trigger);
    if (active && !trigger->collisionState)
        trigger->begunByJump = sequence->isPlaying->boolValue() && !isOnFirstFrame(trigger, current);
    trigger->setTimelineActive(active, false);
}

bool TimeTriggerManager::isOnFirstFrame(TimeTrigger* trigger, double seconds) const
{
    return std::abs(seconds - getStartTime(trigger)) < 0.5 / jmax(1.0, sequence->currentTime->unitSteps);
}

double TimeTriggerManager::onFrameGrid(double seconds) const
{
    const double steps = sequence->currentTime->unitSteps;
    if (steps <= 0) return seconds;
    const double frame = std::round(seconds * steps) / steps;
    const double rounding = 2.0 * std::numeric_limits<float>::epsilon() * jmax(1.0, std::abs(seconds));
    return std::abs(frame - seconds) <= jmin(rounding, 0.25 / steps) ? frame : seconds;
}

void TimeTriggerManager::limitToSequence(TimeTrigger* trigger)
{
    // The total time as it will be: a change of fps reaches the layers before it.
    const double steps = jmax(1, sequence->fps->intValue());
    const double total = sequence->totalTime->getStepSnappedValueFor(sequence->totalTime->doubleValue());
    trigger->time->setRange(0, std::floor(total * steps + 1e-3) / steps);
}

bool TimeTriggerManager::putOnFrames(TimeTrigger* trigger)
{
    framesPerSecond = sequence->fps->intValue();
    limitToSequence(trigger);
    return trigger->setFrameRate(framesPerSecond);
}

void TimeTriggerManager::frameGridChanged()
{
    if (framesPerSecond != sequence->fps->intValue())
    {
        framesPerSecond = sequence->fps->intValue();
        int moved = 0;
        Array<TimeTrigger*> triggers;   // a copy: a time that changes sorts the items
        triggers.addArray(items);
        for (auto* trigger : triggers) if (putOnFrames(trigger)) ++moved;
        if (moved > 0) NLOG(layer->niceName, moved << " trigger(s) moved to the nearest frame at " << framesPerSecond << " fps");
    }
    indexMovedTriggers();
}

void TimeTriggerManager::indexMovedTriggers()
{
    // Only the triggers that move: indexing one again forgets that it was evaluated at the cursor.
    std::vector<TimeTrigger*> moved;
    for (const auto& indexed : indexedTriggers)
        if (indexed.second.startTime != getStartTime(indexed.first) || indexed.second.endTime != getEndTime(indexed.first))
            moved.push_back(indexed.first);
    for (auto* trigger : moved) indexTrigger(trigger);
}

void TimeTriggerManager::indexTrigger(TimeTrigger* trigger)
{
    const auto old = indexedTriggers.find(trigger);
    const auto order = old == indexedTriggers.end() ? nextOrder++ : old->second.order;
    {
        const ScopedValueSetter<bool> suspended(tickListSuspended, true);
        removeItemInternal(trigger);
    }
    tickTriggersById[trigger->tickId] = trigger;
    const double startTime = getStartTime(trigger), endTime = getEndTime(trigger);
    auto start = boundaries.emplace(startTime, Boundary { trigger, true, order });
    const bool hasEnd = trigger->length->floatValue() > 0;
    if (hasEnd) durationTriggers.insert(trigger);
    auto end = hasEnd ? boundaries.emplace(endTime,
        Boundary { trigger, false, order }) : boundaries.end();
    indexedTriggers.emplace(trigger, IndexedTrigger { start, end, hasEnd, order, startTime, endTime });
    reconcileTrigger(trigger, sequence->currentTime->doubleValue());
    publishTickList();
}

void TimeTriggerManager::reconcileDurations(double time)
{
    for (auto* trigger : durationTriggers) reconcileTrigger(trigger, time);
}

void TimeTriggerManager::reorderItems()
{
    // Equal-time cues keep their saved order, including during bulk load/paste.
    items.sort(comparator, true);
    controllableContainers.clear();
    controllableContainers.addArray(items);
    baseManagerListeners.call(&ManagerListener::itemsReordered);
    managerNotifier.addMessage(new ManagerEvent(ManagerEvent::ITEMS_REORDERED));
    refreshBoundaryOrder();
}

void TimeTriggerManager::refreshBoundaryOrder()
{
    ++dispatchRevision;
    std::size_t order = 0;
    for (auto* trigger : items)
    {
        auto it = indexedTriggers.find(trigger);
        if (it == indexedTriggers.end()) continue;
        it->second.order = order;
        it->second.start->second.order = order;
        if (it->second.hasEnd) it->second.end->second.order = order;
        ++order;
    }
    nextOrder = order;
    publishTickList();
}

void TimeTriggerManager::setItemIndex(TimeTrigger* trigger, int newIndex, bool addToUndo)
{
    BaseManager::setItemIndex(trigger, newIndex, addToUndo);
    refreshBoundaryOrder();
}

void TimeTriggerManager::onControllableFeedbackUpdate(ControllableContainer* cc, Controllable* c)
{
    auto* trigger = dynamic_cast<TimeTrigger*>(cc);
    if (trigger == nullptr || !items.contains(trigger)) return;
    if (c == trigger->time || c == trigger->length)
    {
        indexTrigger(trigger);
        if (c == trigger->time) reorderItems();
    }
    else if (c == trigger->enabled) publishTickList();
}

void TimeTriggerManager::executeTriggersTimespan(float startTime, float endTime, bool forward, bool onlyUntrigger)
{
    processTimeChange({ forward ? startTime : endTime, forward ? endTime : startTime,
        onlyUntrigger ? Sequence::TimeChangeKind::Seek : Sequence::TimeChangeKind::Playback,
        sequence->isPlaying->boolValue(), true, sequence->transportRevision.load() });
}

bool TimeTriggerManager::processTimeChange(const Sequence::TimeChange& change, bool includeFrom)
{
    if (isClearing || sequence->isClearing || change.revision != sequence->transportRevision.load()) return false;
    const bool enabled = layer->enabled->boolValue() && sequence->enabled->boolValue()
        && !sequence->isCurrentlyLoadingData && !isCurrentlyLoadingData
        && !(Engine::mainEngine && Engine::mainEngine->isLoadingFile);
    const bool forward = change.currentTime > change.previousTime
        || (change.currentTime == change.previousTime && (!includeFrom || sequence->playSpeed->floatValue() >= 0));
    const bool seek = change.kind == Sequence::TimeChangeKind::Seek || change.kind == Sequence::TimeChangeKind::Cue;
    const bool tickDriven = sequence->isTickDriven();
    if (!seek)
    {
        // Tick-driven: the triggers crossed by playback are the tick's to find (SequenceTickDriver).
        if (tickDriven) { ++playbackEvaluationsTickDriven; jassertfalse; return false; }
        ++playbackEvaluationsThreadDriven;
    }
    // Tick-driven: the playhead moved since the cursor was noted, with nothing dispatched in between.
    if (tickDriven && change.previousTime != pointCursorTime) pointsAtCursor.clear();
    const bool cursorWasPublished = tickDriven && tickList != nullptr && tickList->hasCursor;
    const double low = jmin(change.previousTime, change.currentTime);
    const double high = jmax(change.previousTime, change.currentTime);
    struct Action { double time; Boundary boundary; bool active; bool point; bool rewind; bool evaluate; bool jump = false; };
    std::vector<Action> actions;
    std::set<TimeTrigger*> syncDurations;
    auto eligible = [&](TimeTrigger* t)
    {
        return enabled && t->enabled->boolValue()
            && (!seek || t->shouldEvaluateSeek(forward, change.playing,
                change.evaluateSkippedData || ModifierKeys::getCurrentModifiers().isCtrlDown()));
    };
    // A reverse wrap can start inside a block extending beyond the sequence end,
    // without crossing that block's end boundary. Keep these entries in the same
    // ordered event stream as point cues so transport-changing cues cancel them.
    if (includeFrom && !forward)
        for (auto* trigger : durationTriggers)
            if (!trigger->collisionState && change.previousTime >= getStartTime(trigger)
                && change.previousTime < getEndTime(trigger))
            {
                const auto indexed = indexedTriggers.find(trigger);
                if (indexed != indexedTriggers.end())
                    actions.push_back({ change.previousTime, { trigger, true, indexed->second.order },
                        true, false, false, eligible(trigger) });
            }
    for (auto it = boundaries.lower_bound(low); it != boundaries.end() && it->first <= high; ++it)
    {
        auto* trigger = dynamic_cast<TimeTrigger*>(it->second.trigger.get());
        if (!trigger) continue;
        const bool point = trigger->length->floatValue() <= 0;
        const double time = it->first;
        if (point)
        {
            const bool crossed = forward ? (time > change.previousTime && time <= change.currentTime)
                : seek ? (time > change.currentTime && time <= change.previousTime)
                : (time >= change.currentTime && time < change.previousTime);
            if (crossed || (includeFrom && time == change.previousTime
                && (pointCursorTime != time || !pointsAtCursor.count(trigger))))
                actions.push_back({ time, it->second, true, true, seek && !forward, eligible(trigger) });
        }
        else if (seek && !(forward && trigger->replayForwardSeek()))
            syncDurations.insert(trigger);
        else
        {
            const bool crossed = forward ? (time > change.previousTime && time <= change.currentTime)
                : (time <= change.previousTime && time > change.currentTime);
            if (crossed || (forward && time == change.previousTime && it->second.enter && !trigger->collisionState)
                || (includeFrom && forward && time == change.previousTime))
                actions.push_back({ time, it->second, forward ? it->second.enter : !it->second.enter,
                    false, false, eligible(trigger) });
        }
    }
    if (seek)
    {
        // A consequence can seek before an earlier span has finished dispatching.
        // Query all duration blocks at the destination, including those not entered yet.
        // Point cues remain indexed and are never scanned here.
        for (auto* trigger : durationTriggers)
        {
            const double start = getStartTime(trigger);
            const double end = getEndTime(trigger);
            const bool crossedBoundary = (start > change.previousTime && start <= change.currentTime)
                || (end > change.previousTime && end <= change.currentTime);
            if (!(forward && trigger->replayForwardSeek() && crossedBoundary)) syncDurations.insert(trigger);
        }
        for (auto* trigger : syncDurations)
        {
            const bool active = change.currentTime >= getStartTime(trigger)
                && change.currentTime < getEndTime(trigger);
            if (active == trigger->collisionState) continue;
            const auto indexed = indexedTriggers.find(trigger);
            if (indexed == indexedTriggers.end()) continue;
            const double boundaryTime = forward != active ? getEndTime(trigger) : getStartTime(trigger);
            // While playing, a jump into the middle of a length does not restart an animation, unless
            // the trigger itself says that such a jump counts (cmixer, begunByJump).
            const bool inherits = (forward ? trigger->forwardSeek : trigger->backwardSeek)
                ->getValueDataAsEnum<TimeTrigger::SeekEvaluation>() == TimeTrigger::inheritSeek;
            actions.push_back({ boundaryTime, { trigger, active, indexed->second.order },
                active, false, !forward && !active, eligible(trigger),
                change.playing && inherits && !isOnFirstFrame(trigger, change.currentTime) });
        }
    }
    std::stable_sort(actions.begin(), actions.end(), [forward](const Action& a, const Action& b)
    {
        if (a.time != b.time) return forward ? a.time < b.time : a.time > b.time;
        return a.boundary.order < b.boundary.order;
    });
    // Selection precedes condition evaluation: an invalid latest cue runs its FALSE block.
    if (seek && forward && (int)layer->forwardSeekPoints->getValueData() == 1)
    {
        auto last = actions.end();
        for (auto it = actions.begin(); it != actions.end(); ++it) if (it->point && it->evaluate) last = it;
        for (auto it = actions.begin(); it != actions.end(); ++it)
            if (it->point && it != last) it->evaluate = false;
    }
    const auto generation = ++dispatchRevision;
    if (pointCursorTime != change.currentTime) pointsAtCursor.clear();
    pointCursorTime = change.currentTime;
    WeakReference<ControllableContainer> safeThis(this), safeSequence(sequence);
    for (const auto& action : actions)
    {
        auto* trigger = dynamic_cast<TimeTrigger*>(action.boundary.trigger.get());
        if (!trigger || !indexedTriggers.count(trigger)) continue;
        if (!action.point)
        {
            if (action.active) { activeDurations.insert(trigger); trigger->begunByJump = action.jump; trigger->startedByTick = false; }
            else activeDurations.erase(trigger);
        }
        else if (action.rewind) pointsAtCursor.erase(trigger);
        else if (action.evaluate && action.time == pointCursorTime) pointsAtCursor.insert(trigger);
        trigger->setTimelineActive(action.active && !action.rewind, action.evaluate, action.rewind);
        if (safeThis == nullptr || safeSequence == nullptr) return false;
        if (isClearing || sequence->isClearing || dispatchRevision != generation
            || sequence->transportRevision.load() != change.revision)
        {
            if (!isClearing && !sequence->isClearing) reconcileDurations(sequence->currentTime->doubleValue());
            return false;
        }
    }
    // Visits initialized silently by edits/loading can evaluate on the next playback update.
    if (!seek && enabled)
    {
        std::vector<WeakReference<ControllableContainer>> active;
        for (auto* trigger : activeDurations) active.emplace_back(trigger);
        for (const auto& weak : active)
        {
            if (auto* trigger = dynamic_cast<TimeTrigger*>(weak.get())) trigger->evaluateCurrentVisit();
            if (safeThis == nullptr || safeSequence == nullptr) return false;
            if (dispatchRevision != generation || sequence->transportRevision.load() != change.revision)
            { reconcileDurations(sequence->currentTime->doubleValue()); return false; }
        }
    }
    // Tick-driven: which point triggers this seek evaluated where it landed, for the tick to
    // know when playback starts from there.
    if (tickDriven && (cursorWasPublished || !pointsAtCursor.empty())) publishTickList();
    return true;
}

void TimeTriggerManager::sequenceTimeChanged(Sequence*, const Sequence::TimeChange& change)
{
    if (change.fromTick) { tickPositionChanged(change); return; }
    if (change.kind != Sequence::TimeChangeKind::Loop) { processTimeChange(change); return; }
    const bool forward = sequence->playSpeed->floatValue() >= 0;
    const double boundary = forward ? sequence->totalTime->doubleValue() : 0.0;
    WeakReference<ControllableContainer> safeThis(this), safeSequence(sequence);
    if (!processTimeChange({ change.previousTime, boundary, Sequence::TimeChangeKind::Playback,
        change.playing, true, change.revision })) return;
    if (safeThis == nullptr || safeSequence == nullptr || sequence->transportRevision.load() != change.revision) return;
    std::vector<WeakReference<ControllableContainer>> outgoing;
    for (auto* t : activeDurations) outgoing.emplace_back(t);
    activeDurations.clear();
    const auto generation = dispatchRevision;
    for (auto weak : outgoing)
    {
        if (auto* trigger = dynamic_cast<TimeTrigger*>(weak.get()))
            trigger->setTimelineActive(false, layer->enabled->boolValue() && sequence->enabled->boolValue());
        if (safeThis == nullptr || safeSequence == nullptr || sequence->transportRevision.load() != change.revision) return;
        if (dispatchRevision != generation)
        { if (!isClearing && !sequence->isClearing) reconcileDurations(sequence->currentTime->doubleValue()); return; }
    }
    processTimeChange({ forward ? 0.0 : sequence->totalTime->doubleValue(), change.currentTime,
        Sequence::TimeChangeKind::Playback, change.playing, true, change.revision }, true);
}

void TimeTriggerManager::sequenceCurrentTimeChanged(Sequence*, float previous, bool evaluate)
{
    processTimeChange({ previous, sequence->currentTime->doubleValue(), sequence->isSeeking
        || !sequence->isPlaying->boolValue() ? Sequence::TimeChangeKind::Seek : Sequence::TimeChangeKind::Playback,
        sequence->isPlaying->boolValue(), evaluate, sequence->transportRevision.load() });
}

void TimeTriggerManager::sequencePlayStateChanged(Sequence*)
{
    if (!sequence->isPlaying->boolValue()) return;
    if (sequence->isTickDriven()) return;   // the tick fires what lies at the position playback starts from
    const double time = sequence->currentTime->doubleValue();
    processTimeChange({ time, time, Sequence::TimeChangeKind::Playback, true, true, sequence->transportRevision.load() }, true);
}

void TimeTriggerManager::sequenceTotalTimeChanged(Sequence*)
{
    Array<TimeTrigger*> triggers;
    triggers.addArray(items);
    for (auto* trigger : triggers) limitToSequence(trigger);
    indexMovedTriggers();   // the ends that were or are now cut off
}

void TimeTriggerManager::sequencePlayDirectionChanged(Sequence*) {}
void TimeTriggerManager::sequenceLooped(Sequence*) {} // The typed loop update owns visit completion.

void TimeTriggerManager::triggerAllConsequences(bool state)
{
    if (!layer->enabled->boolValue() || !sequence->enabled->boolValue()) return;
    std::vector<WeakReference<ControllableContainer>> snapshot;
    for (auto* trigger : items) snapshot.emplace_back(trigger);
    const auto generation = dispatchRevision;
    const auto revision = sequence->transportRevision.load();
    WeakReference<ControllableContainer> safeThis(this), safeSequence(sequence);
    for (const auto& weak : snapshot)
    {
        if (auto* trigger = dynamic_cast<TimeTrigger*>(weak.get())) trigger->dispatchConsequences(state);
        if (safeThis == nullptr || safeSequence == nullptr) return;
        if (dispatchRevision != generation || sequence->transportRevision.load() != revision) return;
    }
}

//==============================================================================
// Tick-driven sequences. See TimeTriggerManager.h and SequenceTickDriver.h.

void TimeTriggerManager::buildTickList()
{
    if (!sequence->isTickDriven() || isClearing || sequence->isClearing) { tickList.reset(); return; }

    auto list = std::make_shared<SequenceTickTriggerList>();
    list->managerId = tickId;
    list->enabled = layer->enabled->boolValue() && sequence->enabled->boolValue();
    list->hasCursor = !pointsAtCursor.empty();
    list->cursorSeconds = pointCursorTime;

    std::map<TimeTrigger*, std::uint32_t> entryOf;
    list->entries.reserve(indexedTriggers.size());
    for (const auto& indexed : indexedTriggers)
    {
        TimeTrigger* trigger = indexed.first;
        SequenceTickTriggerList::Entry entry;
        entry.id = trigger->tickId;
        entry.time = indexed.second.startTime;
        entry.hasLength = trigger->length->floatValue() > 0;
        entry.end = indexed.second.endTime;
        entry.order = static_cast<std::uint32_t>(indexed.second.order);
        entry.enabled = trigger->enabled->boolValue();
        entry.edgeToken = trigger->getTickEdgeToken();
        entry.evaluatedAtCursor = pointsAtCursor.count(trigger) > 0;
        const auto index = static_cast<std::uint32_t>(list->entries.size());
        entryOf[trigger] = index;
        if (entry.hasLength) list->withLength.push_back(index);
        list->entries.push_back(entry);
    }

    // The same boundaries in the same order as processTimeChange walks them.
    list->boundaries.reserve(boundaries.size());
    for (const auto& boundary : boundaries)
    {
        auto* trigger = dynamic_cast<TimeTrigger*>(boundary.second.trigger.get());
        const auto entry = trigger != nullptr ? entryOf.find(trigger) : entryOf.end();
        if (entry == entryOf.end()) continue;
        list->boundaries.push_back({ boundary.first, entry->second, boundary.second.enter });
    }

    tickList = std::move(list);
}

void TimeTriggerManager::publishTickList()
{
    if (tickListSuspended) return;
    if (!sequence->isTickDriven())
    {
        tickList.reset();
        return;
    }
    if (isClearing || sequence->isClearing) return;
    buildTickList();
    sequence->publishTickContent();
}

void TimeTriggerManager::dispatchTickSpan(const TickSpan& span, const TickAction* actions, int numActions)
{
    if (isClearing || sequence->isClearing || !sequence->isTickDriven()) return;
    if (span.revision < sequence->tickStaleBefore || span.serial == tickCancelledSerial) { ++tickSpansStale; return; }

    // What the tick could not know: a trigger with a length that is inside its length already.
    struct Pending { WeakReference<ControllableContainer> trigger; TickAction action; };
    std::vector<Pending> pending;
    pending.reserve(static_cast<std::size_t>(numActions));
    for (int i = 0; i < numActions; ++i)
    {
        const auto found = tickTriggersById.find(actions[i].triggerId);
        if (found == tickTriggersById.end()) continue;   // removed since the tick saw it
        if (actions[i].needsInactive && found->second->collisionState) continue;
        pending.push_back({ found->second, actions[i] });
    }

    const auto generation = ++dispatchRevision;
    const bool cursorWasPublished = tickList != nullptr && tickList->hasCursor;
    if (pointCursorTime != span.current) pointsAtCursor.clear();
    pointCursorTime = span.current;
    if (cursorWasPublished && pointsAtCursor.empty()) publishTickList();   // the tick stops trusting the old cursor

    WeakReference<ControllableContainer> safeThis(this), safeSequence(sequence);
    const auto transportRevision = sequence->transportRevision.load();
    const auto staleBefore = sequence->tickStaleBefore;
    for (const auto& p : pending)
    {
        auto* trigger = dynamic_cast<TimeTrigger*>(p.trigger.get());
        if (!trigger || !indexedTriggers.count(trigger)) continue;
        const TickAction& action = p.action;
        if (!action.point)
        {
            if (action.active)
            {
                activeDurations.insert(trigger);
                trigger->begunByJump = false;
                // needsInactive: playback may have begun on this very frame, which the tick has seen to.
                if (!action.needsInactive) trigger->startedByTick = false;
            }
            else activeDurations.erase(trigger);
        }
        else if (action.evaluate && action.time == pointCursorTime) pointsAtCursor.insert(trigger);

        tickEdgeTokenInDispatch = action.edgeToken;
        trigger->setTimelineActive(action.active, action.evaluate, false);
        // Playback began on its first frame, where the playhead had been put before: the visit is on
        // already and has not run. It runs here, with the token, not once more later without it.
        if (safeThis != nullptr && p.trigger != nullptr && !action.point && action.active && action.evaluate) trigger->evaluateCurrentVisit();
        tickEdgeTokenInDispatch = 0;

        if (safeThis == nullptr || safeSequence == nullptr) return;
        if (isClearing || sequence->isClearing || dispatchRevision != generation
            || sequence->transportRevision.load() != transportRevision || sequence->tickStaleBefore != staleBefore)
        {
            // A consequence seeked, or edited this layer: the rest of this move is not dispatched.
            tickCancelledSerial = span.serial;
            if (!isClearing && !sequence->isClearing) reconcileDurations(sequence->currentTime->doubleValue());
            return;
        }
    }
}

void TimeTriggerManager::tickStartedInside(std::uint64_t triggerId)
{
    const auto found = tickTriggersById.find(triggerId);
    if (found != tickTriggersById.end()) found->second->startedByTick = true;
}

void TimeTriggerManager::dispatchTickLoopExit(const TickSpan& span)
{
    if (isClearing || sequence->isClearing || !sequence->isTickDriven()) return;
    if (span.revision < sequence->tickStaleBefore || span.serial == tickCancelledSerial) { ++tickSpansStale; return; }

    // As sequenceTimeChanged does between the two halves of a loop.
    WeakReference<ControllableContainer> safeThis(this), safeSequence(sequence);
    const auto transportRevision = sequence->transportRevision.load();
    std::vector<WeakReference<ControllableContainer>> outgoing;
    for (auto* t : activeDurations) outgoing.emplace_back(t);
    activeDurations.clear();
    const auto generation = dispatchRevision;
    for (auto weak : outgoing)
    {
        if (auto* trigger = dynamic_cast<TimeTrigger*>(weak.get()))
            trigger->setTimelineActive(false, layer->enabled->boolValue() && sequence->enabled->boolValue());
        if (safeThis == nullptr || safeSequence == nullptr) return;
        if (sequence->transportRevision.load() != transportRevision) { tickCancelledSerial = span.serial; return; }
        if (dispatchRevision != generation)
        {
            tickCancelledSerial = span.serial;
            if (!isClearing && !sequence->isClearing) reconcileDurations(sequence->currentTime->doubleValue());
            return;
        }
    }
}

bool TimeTriggerManager::evaluateActiveDurations(std::uint64_t generation, std::uint64_t revision)
{
    WeakReference<ControllableContainer> safeThis(this), safeSequence(sequence);
    std::vector<WeakReference<ControllableContainer>> active;
    for (auto* trigger : activeDurations) active.emplace_back(trigger);
    for (const auto& weak : active)
    {
        if (auto* trigger = dynamic_cast<TimeTrigger*>(weak.get())) trigger->evaluateCurrentVisit();
        if (safeThis == nullptr || safeSequence == nullptr) return false;
        if (dispatchRevision != generation || sequence->transportRevision.load() != revision)
        { reconcileDurations(sequence->currentTime->doubleValue()); return false; }
    }
    return true;
}

void TimeTriggerManager::tickPositionChanged(const Sequence::TimeChange& change)
{
    // What the message thread hears of the tick's moves: no crossing is looked for here.
    if (isClearing || sequence->isClearing) return;
    const bool cursorWasPublished = tickList != nullptr && tickList->hasCursor;
    if (pointCursorTime != change.currentTime) pointsAtCursor.clear();
    pointCursorTime = change.currentTime;
    if (cursorWasPublished && pointsAtCursor.empty()) publishTickList();

    if (change.kind == Sequence::TimeChangeKind::Seek || change.kind == Sequence::TimeChangeKind::Cue)
    {
        // A nested sequence put somewhere else by its parent: lengths begin or end silently.
        reconcileDurations(change.currentTime);
        return;
    }

    // The conditions of triggers with a length are looked at again on every playback update,
    // as processTimeChange does after its crossings.
    const bool enabled = layer->enabled->boolValue() && sequence->enabled->boolValue()
        && !sequence->isCurrentlyLoadingData && !isCurrentlyLoadingData
        && !(Engine::mainEngine && Engine::mainEngine->isLoadingFile);
    if (enabled && !activeDurations.empty()) evaluateActiveDurations(dispatchRevision, change.revision);
}

int TimeTriggerManager::compareTime(TimeTrigger* t1, TimeTrigger* t2)
{
    return t1->time->floatValue() < t2->time->floatValue() ? -1
        : t1->time->floatValue() > t2->time->floatValue() ? 1 : 0;
}
