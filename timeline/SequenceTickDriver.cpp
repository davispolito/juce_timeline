/*
  ==============================================================================

	SequenceTickDriver.cpp

	See SequenceTickDriver.h.

  ==============================================================================
*/

struct SequenceTickDriver::Walk
{
	std::int64_t outputFrame = 0;
	int outputFramesPerSecond = 60;
	Crossing* crossings = nullptr;
	int capacity = 0;
	StartedInside* startedInside = nullptr;
	int startedInsideCapacity = 0;
	Result result;
};

namespace
{
	/** How far the next float is: what a float parameter cannot hold of its value. */
	double tickFloatSpacing(float value) noexcept
	{
		const float magnitude = std::abs(value);
		return static_cast<double>(std::nextafter(magnitude, std::numeric_limits<float>::infinity()) - magnitude);
	}
}

SequenceTickDriver::SequenceTickDriver(int messageQueueCapacity) :
	toMessageThread(static_cast<std::size_t>(nextPowerOfTwo(jmax(64, messageQueueCapacity))))
{
}

SequenceTickDriver::~SequenceTickDriver()
{
	stopTimer();
	{
		const ScopedLock lock(sequencesLock);
		for (auto* s : known) if (s->tickDriver == this) s->tickDriver = nullptr;
		known.clear();
		roots.clear();
	}
	// The owner has stopped the tick; a walk that is still inside ends before the plan goes.
	plan.publish(nullptr);
	SequenceTickEpoch::waitUntilQuiescent();
}

//==============================================================================
// Message thread.

void SequenceTickDriver::addSequence(Sequence* sequence)
{
	if (sequence == nullptr) return;
	{
		const ScopedLock lock(sequencesLock);
		roots.addIfNotAlreadyThere(sequence);
		known.addIfNotAlreadyThere(sequence);
	}
	sequence->tickDriver = this;
	markPlanDirty();
	startDelivery();
}

void SequenceTickDriver::removeSequence(Sequence* sequence)
{
	if (sequence == nullptr) return;
	{
		const ScopedLock lock(sequencesLock);
		roots.removeAllInstancesOf(sequence);
		known.removeAllInstancesOf(sequence);
	}
	if (sequence->tickDriver == this) sequence->tickDriver = nullptr;
	markPlanDirty();
}

void SequenceTickDriver::rebuildPlan()
{
	planDirty.store(false);

	Array<Sequence*> rootsNow;
	{
		const ScopedLock lock(sequencesLock);
		rootsNow = roots;
	}

	// The graph: a sequence, and the sequences its blocks play.
	struct Info
	{
		Sequence* sequence = nullptr;
		bool root = false, placed = false;
		int incoming = 0;
		std::vector<int> children;
	};
	std::vector<Info> infos;
	std::map<Sequence*, int> indexOf;
	const auto indexFor = [&](Sequence* s, bool root)
	{
		const auto found = indexOf.find(s);
		if (found != indexOf.end())
		{
			if (root) infos[static_cast<std::size_t>(found->second)].root = true;
			return found->second;
		}
		Info info;
		info.sequence = s;
		info.root = root;
		infos.push_back(info);
		const int index = static_cast<int>(infos.size()) - 1;
		indexOf[s] = index;
		return index;
	};
	const std::function<bool(int, int)> reaches = [&](int from, int to)
	{
		if (from == to) return true;
		for (int child : infos[static_cast<std::size_t>(from)].children)
			if (reaches(child, to)) return true;
		return false;
	};

	for (auto* s : rootsNow) if (!s->isClearing) indexFor(s, true);

	auto next = std::make_unique<Plan>();
	Array<SequenceBlockLayer*> blockLayers;
	for (std::size_t i = 0; i < infos.size(); ++i)   // grows as blocks lead to more sequences
	{
		Sequence* s = infos[i].sequence;
		if (s->layerManager == nullptr) continue;
		for (auto* layer : s->layerManager->items)
		{
			auto* blockLayer = dynamic_cast<SequenceBlockLayer*>(layer);
			if (blockLayer == nullptr) continue;
			blockLayers.add(blockLayer);
			for (auto* item : blockLayer->blockManager.items)
			{
				auto* block = dynamic_cast<SequenceBlock*>(item);
				if (block == nullptr) continue;
				Sequence* child = block->getTargetSequence();
				if (child == nullptr || child->isClearing)
				{
					block->setTickRefused(false, false);
					continue;
				}

				// A block whose sequence leads back here is refused: the edges are taken in the
				// order of the sequences, layers and blocks, and the one that would close a
				// circle is left out.
				const int c = indexFor(child, false);
				const bool cycle = child == s || reaches(c, static_cast<int>(i));
				block->setTickRefused(cycle, cycle ? false : block->tickRefusedSecondParent);
				if (cycle)
				{
					next->refusedBlocks.push_back(block->tickId);
					continue;
				}
				if (s->isTickDriven() && !child->isTickDriven())
					LOGWARNING("Sequence " << child->niceName << " is not tick-driven: the block in " << s->niceName << " does not play it.");
				infos[i].children.push_back(c);
				++infos[static_cast<std::size_t>(c)].incoming;
			}
		}
	}
	std::sort(next->refusedBlocks.begin(), next->refusedBlocks.end());

	// Parents first; among those that are ready, the order they were found in.
	for (std::size_t placed = 0; placed < infos.size(); ++placed)
	{
		std::size_t pick = infos.size();
		for (std::size_t i = 0; i < infos.size(); ++i)
			if (!infos[i].placed && infos[i].incoming == 0) { pick = i; break; }
		if (pick == infos.size()) break;   // cannot happen: no circle was let in
		infos[pick].placed = true;
		for (int child : infos[pick].children) --infos[static_cast<std::size_t>(child)].incoming;
		next->order.push_back({ infos[pick].sequence->tickNode, infos[pick].root });
	}

	{
		const ScopedLock lock(sequencesLock);
		for (auto* s : known)
			if (indexOf.find(s) == indexOf.end() && s->tickDriver == this) s->tickDriver = nullptr;
		known.clear();
		for (const auto& info : infos)
		{
			known.add(info.sequence);
			info.sequence->tickDriver = this;
		}
	}

	plan.publish(std::move(next));
	for (auto* blockLayer : blockLayers) blockLayer->updateTickHold();
}

void SequenceTickDriver::setDeliveryRate(int callsPerSecond)
{
	deliveryRate = callsPerSecond;
	if (deliveryRate <= 0) stopTimer();
	else if (isTimerRunning()) startTimerHz(deliveryRate);
}

void SequenceTickDriver::startDelivery()
{
	if (deliveryRate <= 0) return;
	if (!MessageManager::existsAndIsCurrentThread())
	{
		WeakReference<SequenceTickDriver> safeThis(this);
		MessageManager::callAsync([safeThis]() { if (safeThis != nullptr) safeThis->startDelivery(); });
		return;
	}
	if (!isTimerRunning()) startTimerHz(deliveryRate);
}

void SequenceTickDriver::timerCallback()
{
	deliver();
}

bool SequenceTickDriver::deliver()
{
	if (planDirty.load() && !(Engine::mainEngine != nullptr && Engine::mainEngine->isLoadingFile)) rebuildPlan();

	WeakReference<SequenceTickDriver> safeThis(this);
	bool any = deliverTriggers();
	if (safeThis == nullptr) return any;

	std::vector<WeakReference<ControllableContainer>> sequences;
	if (const Plan* p = plan.peek())
		for (const auto& item : p->order)
			if (Sequence* s = item.node->sequence.load()) sequences.emplace_back(s);

	for (const auto& weak : sequences)
	{
		if (auto* s = dynamic_cast<Sequence*>(weak.get()))
			if (!s->isClearing) any = s->deliverTickUpdates() || any;
		if (safeThis == nullptr) return any;
	}

	plan.collect();
	return any;
}

bool SequenceTickDriver::deliverTriggers()
{
	if (delivering) return false;   // a trigger seeked while it was being dispatched

	std::vector<SequenceTickRecord> batch;
	SequenceTickRecord record;
	while (toMessageThread.pop(record)) batch.push_back(record);
	if (batch.empty()) return false;

	delivering = true;
	WeakReference<SequenceTickDriver> safeThis(this);
	std::vector<TimeTriggerManager::TickAction> actions;
	for (std::size_t i = 0; i < batch.size(); ++i)
	{
		const SequenceTickRecord& r = batch[i];
		const TimeTriggerManager::TickSpan span { r.previous, r.current, r.revision, r.serial, r.outputFrame };
		switch (r.type)
		{
		case SequenceTickRecord::span:
		{
			actions.clear();
			const std::size_t end = jmin(batch.size(), i + 1 + r.count);
			for (std::size_t j = i + 1; j < end; ++j)
			{
				const SequenceTickRecord& a = batch[j];
				if (a.type != SequenceTickRecord::action) continue;
				actions.push_back({ a.target, a.current, a.active, a.point, a.evaluate, a.needsInactive, a.edgeToken });
			}
			i = end - 1;
			if (auto* manager = TimeTriggerManager::findByTickId(r.target))
				manager->dispatchTickSpan(span, actions.data(), static_cast<int>(actions.size()));
			break;
		}

		case SequenceTickRecord::loopExit:
			if (auto* manager = TimeTriggerManager::findByTickId(r.target)) manager->dispatchTickLoopExit(span);
			break;

		case SequenceTickRecord::startedInside:
			if (auto* manager = TimeTriggerManager::findByTickId(r.manager)) manager->tickStartedInside(r.target);
			break;

		case SequenceTickRecord::nestedRefused:
		case SequenceTickRecord::nestedGranted:
			if (auto* block = SequenceBlock::findByTickId(r.target))
			{
				block->setTickRefused(block->tickRefusedCycle, r.type == SequenceTickRecord::nestedRefused);
				if (auto* layer = ControllableUtil::findParentAs<SequenceBlockLayer>(block)) layer->updateTickHold();
			}
			break;

		case SequenceTickRecord::action:
		default:
			break;
		}

		if (safeThis == nullptr) return true;   // what a trigger did took the driver away
	}
	delivering = false;
	return true;
}

//==============================================================================
// The tick's thread.

bool SequenceTickDriver::pushRecord(const SequenceTickRecord& record) noexcept
{
	if (toMessageThread.freeForWriting() < 1)
	{
		++recordsDropped;
		return false;
	}
	toMessageThread.write(record);
	return true;
}

SequenceTickDriver::Result SequenceTickDriver::advance(std::int64_t outputFrame, int outputFramesPerSecond, Crossing* crossings, int crossingCapacity,
	StartedInside* startedInside, int startedInsideCapacity) noexcept
{
	Walk w;
	w.outputFrame = outputFrame;
	w.outputFramesPerSecond = outputFramesPerSecond;
	w.crossings = crossings;
	w.capacity = crossings != nullptr ? crossingCapacity : 0;
	w.startedInside = startedInside;
	w.startedInsideCapacity = startedInside != nullptr ? startedInsideCapacity : 0;

	{
		const SequenceTickEpoch::Scope scope;
		++walk;

		if (const Plan* p = plan.get())
		{
			for (const auto& item : p->order)
			{
				Sequence* s = item.node->sequence.load(std::memory_order_seq_cst);
				if (s == nullptr) continue;   // being cleared

				Sequence::TickNestedState& nested = s->tickNested;
				Sequence::TickAdvance a;
				if (nested.requestWalk == walk)
				{
					// A block of a sequence walked before this one plays it.
					if (nested.requestEntry->refusedAtWalk == static_cast<std::int64_t>(walk) - 1)
					{
						SequenceTickRecord granted;
						granted.type = SequenceTickRecord::nestedGranted;
						granted.target = nested.requestEntry->id;
						granted.outputFrame = outputFrame;
						pushRecord(granted);
					}
					a = s->advanceNested(outputFrame, nested.request);
					if (a.tickDriven) ++w.result.nested;
				}
				else
				{
					if (nested.active) s->releaseNested(outputFrame);
					if (!item.root)
					{
						nested.walkedAt = walk;
						continue;   // only ever moved by a parent
					}
					a = s->advanceToOutputFrame(outputFrame, outputFramesPerSecond);
					if (a.tickDriven) ++w.result.sequences;
				}
				nested.walkedAt = walk;
				if (!a.tickDriven) continue;

				const SequenceTickContent* content = s->tickContent.get();
				if (content == nullptr) continue;
				emitSpans(w, *s, *content, a);
				requestNested(w, *s, *content, a, *p);
			}
		}
	}

	toMessageThread.commit();   // the message thread sees this tick whole
	return w.result;
}

void SequenceTickDriver::emitSpans(Walk& w, Sequence& s, const SequenceTickContent& content, const Sequence::TickAdvance& a) noexcept
{
	Sequence::TickTriggerState& state = s.tickTriggers;
	SequenceTickCursor& cursor = state.cursor;

	if (a.reanchored)
	{
		// As a seek leaves TimeTriggerManager's cursor: what fired at the old position is
		// forgotten unless the playhead is still there.
		const std::uint32_t moves = s.tick.record.state.seekMoves;
		if (moves - state.seekMovesSeen >= 2) cursor.seconds = -1.0;   // away and back between two ticks
		state.seekMovesSeen = moves;
		cursor.moveTo(a.seconds);
		cursor.trustList = !a.nested;   // what a seek evaluated where it landed is in the list
	}

	if (content.triggerLayers.empty())
	{
		if (a.moved || a.looped) { cursor.moveTo(a.seconds); cursor.trustList = false; }
		return;
	}

	const bool forward = a.direction >= 0;
	const std::uint64_t serial = ++nextSerial;

	if (a.began) emitStartedInside(w, s, content, a);

	if (a.started)
		emitSpan(w, s, content, a, { a.seconds, a.seconds, true, forward }, serial);

	if (a.looped)
	{
		// TimeTriggerManager::sequenceTimeChanged for a loop: to the end, then on from the start.
		const double total = SequenceTransportAnchor::secondsForFrame(jmax<std::int64_t>(0, s.tick.record.state.totalFrames), a.framesPerSecond);
		emitSpan(w, s, content, a, { a.previousSeconds, forward ? total : 0.0, false, forward }, serial);
		for (const auto& list : content.triggerLayers)
		{
			SequenceTickRecord exit;
			exit.type = SequenceTickRecord::loopExit;
			exit.target = list->managerId;
			exit.revision = a.revision;
			exit.serial = serial;
			exit.outputFrame = w.outputFrame;
			pushRecord(exit);
		}
		emitSpan(w, s, content, a, { forward ? 0.0 : total, a.seconds, true, forward }, serial);
		cursor.trustList = false;
	}
	else if (a.moved && !a.reanchored)
	{
		emitSpan(w, s, content, a, { a.previousSeconds, a.seconds, false, forward }, serial);
		cursor.trustList = false;
	}
}

void SequenceTickDriver::emitSpan(Walk& w, Sequence& s, const SequenceTickContent& content, const Sequence::TickAdvance& a,
	const SequenceTickSpan& span, std::uint64_t serial) noexcept
{
	SequenceTickCursor& cursor = s.tickTriggers.cursor;

	// Point triggers fired exactly where this span ends: noted after every layer has been
	// asked, because all of them are asked about the cursor as it was before the span.
	std::uint64_t firedAtEnd[SequenceTickCursor::capacity];
	int numFiredAtEnd = 0;
	bool moreFiredAtEnd = false;

	for (const auto& list : content.triggerLayers)
	{
		SequenceTickAction actions[maxActionsPerSpan];
		int dropped = 0;
		const int count = sequenceTickCollect(*list, span, cursor, actions, maxActionsPerSpan, dropped);
		if (dropped > 0) actionsDropped += static_cast<std::uint64_t>(dropped);
		if (count == 0) continue;

		// To the message thread: the span and its actions, or none of them.
		const bool room = toMessageThread.freeForWriting() >= static_cast<std::size_t>(count) + 1;
		if (room)
		{
			SequenceTickRecord header;
			header.type = SequenceTickRecord::span;
			header.count = static_cast<std::uint32_t>(count);
			header.target = list->managerId;
			header.revision = a.revision;
			header.serial = serial;
			header.outputFrame = w.outputFrame;
			header.previous = span.previous;
			header.current = span.current;
			toMessageThread.write(header);
		}
		else recordsDropped += static_cast<std::uint64_t>(count) + 1;

		for (int i = 0; i < count; ++i)
		{
			const SequenceTickAction& action = actions[i];
			const SequenceTickTriggerList::Entry& entry = list->entries[action.entry];
			const bool fires = action.point && action.evaluate;
			// The caller sends the CMiX-bound part on this tick when the tick itself knows that
			// the trigger runs: enabled, and not an entry that depends on whether the playhead
			// is inside the trigger's length already (that the message thread knows).
			const std::uint64_t edgeToken = action.evaluate && !action.needsInactive ? entry.edgeToken : 0;

			if (room)
			{
				SequenceTickRecord r;
				r.type = SequenceTickRecord::action;
				r.active = action.active;
				r.point = action.point;
				r.evaluate = action.evaluate;
				r.needsInactive = action.needsInactive;
				r.target = entry.id;
				r.edgeToken = edgeToken;
				r.revision = a.revision;
				r.serial = serial;
				r.outputFrame = w.outputFrame;
				r.current = action.time;
				toMessageThread.write(r);
			}

			// To the caller.
			if (w.result.crossings < w.capacity)
			{
				Crossing& c = w.crossings[w.result.crossings++];
				c.outputFrame = w.outputFrame;
				c.sequenceId = s.tickNode->id;
				c.managerId = list->managerId;
				c.triggerId = entry.id;
				c.edgeToken = edgeToken;
				c.sequenceFrame = a.frame;
				c.sequenceSeconds = a.seconds;
				c.triggerSeconds = action.time;
				c.point = action.point;
				c.active = action.active;
				c.fires = fires;
				c.conditional = action.needsInactive;
				c.nested = a.nested;
			}
			else ++w.result.crossingsDropped;

			if (fires && action.time == span.current)
			{
				if (numFiredAtEnd < SequenceTickCursor::capacity) firedAtEnd[numFiredAtEnd++] = entry.id;
				else moreFiredAtEnd = true;
			}
		}
	}

	cursor.moveTo(span.current);
	for (int i = 0; i < numFiredAtEnd; ++i) cursor.add(firedAtEnd[i]);
	if (moreFiredAtEnd) cursor.overflowed = true;
}

void SequenceTickDriver::emitStartedInside(Walk& w, Sequence& s, const SequenceTickContent& content, const Sequence::TickAdvance& a) noexcept
{
	// Playback begins at a.seconds: the triggers whose length holds that position. See StartedInside.
	for (const auto& list : content.triggerLayers)
	{
		if (!list->enabled) continue;

		const int first = w.result.startedInside;
		for (std::uint32_t index : list->withLength)
		{
			const SequenceTickTriggerList::Entry& entry = list->entries[index];
			if (!entry.enabled || !(a.seconds >= entry.time && a.seconds < entry.end)) continue;
			if (w.result.startedInside >= w.startedInsideCapacity)
			{
				++w.result.startedInsideDropped;
				continue;
			}

			StartedInside event;
			event.outputFrame = w.outputFrame;
			event.sequenceId = s.tickNode->id;
			event.managerId = list->managerId;
			event.triggerId = entry.id;
			event.edgeToken = entry.edgeToken;
			event.startFrame = a.frame;
			// The trigger's frame: the first whole frame at or after its time, which is the
			// frame the tick fires it on when playing forwards.
			std::int64_t triggerFrame = static_cast<std::int64_t>(std::ceil(entry.time * a.framesPerSecond));
			while (triggerFrame > 0 && SequenceTransportAnchor::secondsForFrame(triggerFrame - 1, a.framesPerSecond) >= entry.time) --triggerFrame;
			while (SequenceTransportAnchor::secondsForFrame(triggerFrame, a.framesPerSecond) < entry.time) ++triggerFrame;
			event.triggerFrame = triggerFrame;
			event.offsetFrames = jmax<std::int64_t>(0, event.startFrame - event.triggerFrame);
			event.offsetSeconds = a.seconds - entry.time;
			event.framesPerSecond = a.framesPerSecond;
			event.triggerSeconds = entry.time;
			event.lengthSeconds = entry.end - entry.time;
			event.nested = a.nested;

			if (entry.edgeToken != 0)
			{
				SequenceTickRecord record;
				record.type = SequenceTickRecord::startedInside;
				record.target = entry.id;
				record.manager = list->managerId;
				record.outputFrame = w.outputFrame;
				pushRecord(record);
			}

			// Within a layer: by the trigger's time, then in the order the triggers were made.
			int place = w.result.startedInside++;
			for (; place > first; --place)
			{
				const StartedInside& before = w.startedInside[place - 1];
				const bool later = before.triggerSeconds > event.triggerSeconds
					|| (before.triggerSeconds == event.triggerSeconds && before.triggerId > event.triggerId);
				if (!later) break;
				w.startedInside[place] = before;
			}
			w.startedInside[place] = event;
		}
	}
}

void SequenceTickDriver::refuse(Walk& w, const SequenceTickBlockList::Entry& entry) noexcept
{
	++nestedRefusals;
	if (entry.refusedAtWalk != static_cast<std::int64_t>(walk) - 1)
	{
		// Said once per time it is refused, not on every tick.
		SequenceTickRecord refused;
		refused.type = SequenceTickRecord::nestedRefused;
		refused.target = entry.id;
		refused.outputFrame = w.outputFrame;
		pushRecord(refused);
	}
	entry.refusedAtWalk = static_cast<std::int64_t>(walk);
}

void SequenceTickDriver::requestNested(Walk& w, Sequence& s, const SequenceTickContent& content, const Sequence::TickAdvance& a, const Plan& p) noexcept
{
	// A sequence plays what its blocks hold only while it plays itself.
	if (!a.playing || s.tick.finished) return;

	const float time = static_cast<float>(a.seconds);   // as LayerBlockManager::getBlockAtTime is asked
	for (const auto& list : content.blockLayers)
	{
		if (!list->enabled) continue;

		const SequenceTickBlockList::Entry* block = nullptr;
		for (const auto& entry : list->entries)
		{
			if (!entry.enabled) continue;
			if (time >= entry.start && time < entry.end) { block = &entry; break; }
		}
		if (block == nullptr || block->child == nullptr) continue;
		if (std::binary_search(p.refusedBlocks.begin(), p.refusedBlocks.end(), block->id)) continue;   // a cycle

		Sequence* child = block->child->sequence.load(std::memory_order_seq_cst);
		if (child == nullptr || child == &s) continue;

		// The block's own loop repeats its core length (LayerBlock::getRelativeTime, without
		// its exception for the core's last instant, which here is the first of the next turn).
		Sequence::TickNestedRequest request;
		double relative = jmax(0.0, a.seconds - static_cast<double>(block->start));
		const double core = block->coreLength;
		if (core > 0)
		{
			const double inside = std::fmod(relative, core);
			request.blockTurn = static_cast<std::int64_t>(std::llround((relative - inside) / core));
			relative = inside;
		}
		request.blockId = block->id;
		request.blockStart = block->start;
		request.blockCoreLength = block->coreLength;
		request.relativeSeconds = relative;
		request.offsetSeconds = block->offset;
		request.startTolerance = tickFloatSpacing(block->start);
		request.offsetTolerance = tickFloatSpacing(static_cast<float>(block->offset));
		request.parentDirection = a.direction < 0 ? -1 : 1;
		request.parentJumped = a.reanchored || a.looped || a.started;

		Sequence::TickNestedState& nested = child->tickNested;
		if (nested.walkedAt == walk)
		{
			++nestedLate;   // the plan is being rebuilt: next walk
			continue;
		}

		if (nested.requestWalk == walk)
		{
			// Two blocks want the same sequence on this walk. The one that had it keeps it;
			// if neither had it, the first one asked.
			const bool hadIt = nested.active && nested.last.blockId == request.blockId;
			if (hadIt)
			{
				refuse(w, *nested.requestEntry);
				nested.request = request;
				nested.requestEntry = block;
			}
			else refuse(w, *block);
		}
		else
		{
			nested.requestWalk = walk;
			nested.request = request;
			nested.requestEntry = block;
		}
	}
}
