/*
  ==============================================================================

	TimeTriggerManager.h
	Created: 10 Dec 2016 12:22:48pm
	Author:  Ben

  ==============================================================================
*/

#pragma once
#include <map>
#include <set>
#include <vector>

class TriggerLayer;


class TimeTriggerManager :
	public BaseManager<TimeTrigger>,
	public Sequence::SequenceListener
{
public:
	TimeTriggerManager(TriggerLayer* layer, Sequence* sequence);
	virtual ~TimeTriggerManager();

	TriggerLayer* layer;
	Sequence* sequence;

	virtual void addTriggerAt(float time, float flagYPos);

	void addItemInternal(TimeTrigger* t, var data) override;
	void addItemsInternal(Array<TimeTrigger*> items, var data) override;
	void removeItemInternal(TimeTrigger*) override;
	void reorderItems() override;
	void setItemIndex(TimeTrigger*, int newIndex, bool addToUndo = true) override;

	Array<TimeTrigger*> addItemsFromClipboard(bool showWarning = true) override;
	bool canAddItemOfType(const String& typeToCheck) override;

	TimeTrigger* getPrevTrigger(float time, bool includeCurrentTime = false);
	TimeTrigger* getNextTrigger(float time, bool includeCurrentTime = false);
	Array<TimeTrigger*> getTriggersInTimespan(float startTime, float endTime, bool includeAlreadyTriggered = false);

	Array<UndoableAction*> getMoveKeysBy(float start, float offset);
	Array<UndoableAction*> getRemoveTimespan(float start, float end);

	void onControllableFeedbackUpdate(ControllableContainer* cc, Controllable* c) override;
	void executeTriggersTimespan(float startTime, float endTime, bool forward, bool onlyUntrigger = false);

	void sequenceCurrentTimeChanged(Sequence* _sequence, float prevTime, bool evaluateSkippedData) override;
	void sequenceTimeChanged(Sequence*, const Sequence::TimeChange&) override;
	bool processTimeChange(const Sequence::TimeChange&, bool includeFrom = false);
	void triggerAllConsequences(bool state);
	void sequencePlayStateChanged(Sequence*) override;
	void sequenceTotalTimeChanged(Sequence*) override;
	void sequencePlayDirectionChanged(Sequence*) override;
	void sequenceLooped(Sequence*) override;

	static int compareTime(TimeTrigger* t1, TimeTrigger* t2);

	// Tick-driven sequences (cmixer, send tick step 2). While its Sequence is tick-driven the
	// manager finds no crossing itself during playback: SequenceTickDriver does, on the tick,
	// from the list published here, and hands what is left for the message thread to
	// dispatchTickSpan. Seeks are still evaluated here, by the thread that seeks.

	/** Names this layer in what the tick hands to the message thread. Never reused. */
	const std::uint64_t tickId;
	static TimeTriggerManager* findByTickId(std::uint64_t id);

	/** The list as last built; Sequence::publishTickContent gathers the layers' lists. */
	std::shared_ptr<const SequenceTickTriggerList> tickList;
	/** The thread that edits: builds the list from the triggers as they are now. */
	void buildTickList();
	/** The Sequence's fps or speed changed. Another fps puts every trigger on the nearest frame of
		the new grid and logs how many moved; another speed moves none. */
	void frameGridChanged();
	/** buildTickList, then the Sequence publishes. Called after every edit. */
	void publishTickList();

	struct TickSpan
	{
		double previous = 0.0, current = 0.0;
		std::uint64_t revision = 0;     // of the transport anchor the tick counted from
		std::uint64_t serial = 0;       // one per advance of the Sequence; the parts of a loop share it
		std::int64_t outputFrame = 0;
	};
	struct TickAction
	{
		std::uint64_t triggerId = 0;
		double time = 0.0;
		bool active = true, point = true, evaluate = true, needsInactive = false;
		std::uint64_t edgeToken = 0;    // not 0: the tick has sent this trigger's CMiX-bound part already
	};
	/** Message thread. The triggers the tick found crossed by one span, in order: the part of
		processTimeChange that comes after the crossings are known. */
	void dispatchTickSpan(const TickSpan& span, const TickAction* actions, int numActions);
	/** Message thread. Between the two spans of a loop: triggers with a length end their visit. */
	void dispatchTickLoopExit(const TickSpan& span);
	/** Message thread. Playback began inside this trigger's length: see TimeTrigger::startedByTick. */
	void tickStartedInside(std::uint64_t triggerId);

	/** Message thread, while dispatchTickSpan runs a trigger: its TickAction::edgeToken, so that
		what is bound to CMiX does not send a second time. 0 otherwise. */
	static std::uint64_t getTickEdgeTokenInDispatch();

	/** How often processTimeChange looked for the triggers crossed by playback (not by a seek)
		on a thread-driven and on a tick-driven Sequence. The second must stay 0: in tick-driven
		mode that is the tick's work. */
	static std::atomic<std::uint64_t> playbackEvaluationsThreadDriven, playbackEvaluationsTickDriven;
	/** Spans and loop exits not dispatched because a seek came after them. */
	static std::atomic<std::uint64_t> tickSpansStale;

private:
	struct Boundary { WeakReference<ControllableContainer> trigger; bool enter; std::size_t order; };
	using BoundaryIndex = std::multimap<double, Boundary>;
	struct IndexedTrigger { BoundaryIndex::iterator start, end; bool hasEnd; std::size_t order; double startTime, endTime; };
	BoundaryIndex boundaries;
	std::map<TimeTrigger*, IndexedTrigger> indexedTriggers;
	std::set<TimeTrigger*> activeDurations;
	std::set<TimeTrigger*> durationTriggers;
	std::size_t nextOrder = 0;
	std::uint64_t dispatchRevision = 0;
	double pointCursorTime = -1;
	std::set<TimeTrigger*> pointsAtCursor;
	void indexTrigger(TimeTrigger*);
	bool isOnFirstFrame(TimeTrigger*, double seconds) const;
	/** Trigger times come through float (the mouse, a snap to the playhead): 0.1 is stored as
		0.100000001 and would be crossed one frame after the playhead's 0.1. A time that is a whole
		frame but for that rounding counts as that frame; any other time stays as it is. */
	double onFrameGrid(double seconds) const;
	/** Puts the trigger on the grid of the Sequence's fps, no later than its last frame. */
	bool putOnFrames(TimeTrigger*);
	void limitToSequence(TimeTrigger*);
	void indexMovedTriggers();
	int framesPerSecond = 0;   // the triggers are on
	double getStartTime(TimeTrigger* t) const { return onFrameGrid(t->time->doubleValue()); }
	/** A length that passes the end of the Sequence ends with it, so that what the trigger turned
		on is turned off. The length itself keeps its value. */
	double getEndTime(TimeTrigger* t) const { return onFrameGrid(jmin(t->time->doubleValue() + t->length->doubleValue(), sequence->totalTime->doubleValue())); }
	void reconcileTrigger(TimeTrigger*, double time);
	void refreshBoundaryOrder();
	void reconcileDurations(double time);

	std::map<std::uint64_t, TimeTrigger*> tickTriggersById;
	std::uint64_t tickCancelledSerial = 0;
	bool tickListSuspended = false;
	void tickPositionChanged(const Sequence::TimeChange&);
	bool evaluateActiveDurations(std::uint64_t generation, std::uint64_t revision);

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TimeTriggerManager)
};
