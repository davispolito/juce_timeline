/*
  ==============================================================================

	SequenceTickDriver.h

	One output frame for a set of tick-driven Sequences (cmixer, send tick step 2):
	advance() moves every Sequence it knows, parents before the sequences their
	blocks play, and finds the triggers each one crossed. It is what cmixer's send
	tick calls once per output frame, and what the tests call in its place.

	The tick's thread            advance()
	The message thread           everything else

	advance() takes no lock it could wait on, allocates nothing and posts no
	message. It reads what the thread that edits published (SequenceTick.h):
	the plan (which Sequences, in which order), each Sequence's trigger lists and
	block lists. It returns the triggers crossed to its caller, who sends what is
	bound to CMiX on that same tick, and queues them for the message thread, where
	deliver() runs what the triggers do there, in the order they were crossed.

	Triggers. A trigger fires when playback crosses it, when playback starts on
	it, and at both ends of a loop, exactly as TimeTriggerManager::processTimeChange
	decides for a thread-driven Sequence. A seek fires nothing on the tick: the
	thread that seeks evaluates it, as before.

	Nested sequences. While a parent plays inside a sequence block, the tick sets
	the time of the block's sequence from the parent's:

	    child time = block offset + (parent time - block start) x child speed

	at the child's own whole frames. The child starts no clock of its own. It
	loops if its loop is on and otherwise stays on its last frame. Its triggers
	fire as its own frames cross them, and those at the position the parent puts
	it on fire when playback starts or restarts there (the block begins, the
	parent loops or is put somewhere else, the block's own loop turns).

	A sequence is played by one block at a time: while one block plays it, a
	second one that wants it is ignored, and warned about on the message thread.
	A block whose sequence leads back to the block's own sequence is never played.

  ==============================================================================
*/

#pragma once

/** What the tick queues for the message thread. Plain data. */
struct SequenceTickRecord
{
	enum Type : std::uint8_t { span, action, loopExit, nestedRefused, nestedGranted, startedInside };

	Type type = span;
	bool active = false, point = false, evaluate = false, needsInactive = false;   // action
	std::uint32_t count = 0;      // span: the number of action records that follow it
	std::uint64_t target = 0;     // span, loopExit: TimeTriggerManager::tickId. action: TimeTrigger::tickId. nested: SequenceBlock::tickId
	std::uint64_t edgeToken = 0;  // action
	std::uint64_t manager = 0;    // startedInside: TimeTriggerManager::tickId; target is the trigger
	std::uint64_t revision = 0, serial = 0;
	std::int64_t outputFrame = 0;
	double previous = 0.0;        // span
	double current = 0.0;         // span; action: the trigger's time
};

class SequenceTickDriver :
	private Timer
{
public:
	/** messageQueueCapacity: records the tick can queue before the message thread looks
		(a power of two). When it is full, what does not fit is dropped and counted. */
	explicit SequenceTickDriver(int messageQueueCapacity = 8192);
	~SequenceTickDriver() override;

	//==============================================================================
	// Message thread.

	/** A Sequence that may play by itself. Sequences its blocks play are found and walked
		without being added. The Sequence must be tick-driven for the tick to move it. */
	void addSequence(Sequence* sequence);
	void removeSequence(Sequence* sequence);

	/** A block was added, removed or given another sequence: the order of the walk is worked
		out again at the next deliver(), or now with rebuildPlan(). */
	void markPlanDirty() noexcept { planDirty.store(true); }
	void rebuildPlan();

	/** Calls per second of deliver() by the driver's own timer; 0: the owner calls it. */
	void setDeliveryRate(int callsPerSecond);
	void startDelivery();

	/** What the tick did since the last call: first the triggers, in the order they were
		crossed, then each Sequence's own time change (Sequence::deliverTickUpdates), parents
		first. Returns whether there was anything. */
	bool deliver();
	/** The triggers only. Does nothing when called from inside itself. */
	bool deliverTriggers();

	//==============================================================================
	// The tick's thread.

	/** One trigger crossed on one output frame. */
	struct Crossing
	{
		std::int64_t outputFrame = 0;
		std::uint64_t sequenceId = 0;    // SequenceTickNode::id
		std::uint64_t managerId = 0;     // TimeTriggerManager::tickId
		std::uint64_t triggerId = 0;     // TimeTrigger::tickId
		std::uint64_t edgeToken = 0;     // not 0: the trigger runs (fired, entered or left) and the caller sends its CMiX-bound part now
		std::int64_t sequenceFrame = 0;  // where the sequence is after this output frame
		double sequenceSeconds = 0.0;
		double triggerSeconds = 0.0;     // the trigger's time, or the end of its length
		bool point = true;               // false: a trigger with a length, entered or left
		bool active = true;              // false: leaving a trigger with a length
		bool fires = true;               // a point trigger that is enabled: it runs what it does
		bool conditional = false;        // a trigger with a length, entered only if the playhead is not inside it already: the message thread knows
		bool nested = false;             // the sequence was moved by a parent's block
	};

	/** Playback began inside a trigger's length (Davis, 2026-12-18).

		A trigger with a length spans [time, time + length): its own time counts as inside, its
		end does not, the same test TimeTriggerManager uses for "the playhead is inside". Whether
		playback then runs forwards or backwards makes no difference. When a
		sequence goes from stopped or paused to playing, or a parent's block begins to play a
		nested sequence, every enabled trigger whose span holds the position playback begins on
		is reported here, once, with how far into the span that position is. Not reported: a
		trigger without a length, a disabled trigger or layer, a loop that lands in a span, a
		seek while playing that lands in one, any later tick inside the span.

		The caller sends what starts the animation at the matching frame. The message thread hears
		of it only for a trigger with an edgeToken (TimeTrigger::startedByTick), so that it does not
		start the animation a second time. At the span's first frame (offsetFrames 0) the ordinary
		crossing of the trigger is reported as well. */
	struct StartedInside
	{
		std::int64_t outputFrame = 0;
		std::uint64_t sequenceId = 0;    // SequenceTickNode::id
		std::uint64_t managerId = 0;     // TimeTriggerManager::tickId
		std::uint64_t triggerId = 0;     // TimeTrigger::tickId
		std::uint64_t edgeToken = 0;     // what the trigger's classifier answered
		std::int64_t startFrame = 0;     // the sequence frame playback begins on
		std::int64_t triggerFrame = 0;   // the first whole frame at or after the trigger's time: the frame the tick fires it on, forwards
		std::int64_t offsetFrames = 0;   // startFrame - triggerFrame, never negative
		double framesPerSecond = 1.0;    // of the sequence's grid: seconds = frames / framesPerSecond (fps / |speed|)
		double offsetSeconds = 0.0;      // the start position minus the trigger's time, not rounded to frames
		double triggerSeconds = 0.0, lengthSeconds = 0.0;
		bool nested = false;             // a parent's block began to play the sequence
	};

	struct Result
	{
		int crossings = 0;              // written to the caller's buffer
		int crossingsDropped = 0;       // did not fit in it
		int startedInside = 0;          // written to the caller's buffer
		int startedInsideDropped = 0;   // did not fit in it
		int sequences = 0;              // moved by their own count
		int nested = 0;                 // moved by a parent's block
	};

	/** One output frame. A buffer may be null when its capacity is 0. */
	Result advance(std::int64_t outputFrame, int outputFramesPerSecond, Crossing* crossings, int crossingCapacity,
		StartedInside* startedInside = nullptr, int startedInsideCapacity = 0) noexcept;

	//==============================================================================
	// Any thread.
	std::atomic<std::uint64_t> recordsDropped { 0 };   // the queue to the message thread was full
	std::atomic<std::uint64_t> actionsDropped { 0 };   // more than maxActionsPerSpan triggers of one layer crossed at once
	std::atomic<std::uint64_t> nestedRefusals { 0 };   // walks on which a block was ignored because another one played its sequence
	std::atomic<std::uint64_t> nestedLate { 0 };       // a block asked for a sequence the walk had passed (the plan was being rebuilt)

	static constexpr int maxActionsPerSpan = 256;

private:
	struct Plan
	{
		struct Item
		{
			std::shared_ptr<SequenceTickNode> node;
			bool root = false;   // may play by itself
		};
		std::vector<Item> order;                   // parents first
		std::vector<std::uint64_t> refusedBlocks;  // SequenceBlock::tickId, sorted: cycles
	};

	SequenceTickSlot<Plan> plan;
	SequenceTickRing<SequenceTickRecord> toMessageThread;

	// The tick's thread.
	std::uint64_t walk = 0;
	std::uint64_t nextSerial = 0;
	struct Walk;
	void emitSpans(Walk&, Sequence&, const SequenceTickContent&, const Sequence::TickAdvance&) noexcept;
	void emitSpan(Walk&, Sequence&, const SequenceTickContent&, const Sequence::TickAdvance&, const SequenceTickSpan&, std::uint64_t serial) noexcept;
	void emitStartedInside(Walk&, Sequence&, const SequenceTickContent&, const Sequence::TickAdvance&) noexcept;
	void requestNested(Walk&, Sequence&, const SequenceTickContent&, const Sequence::TickAdvance&, const Plan&) noexcept;
	void refuse(Walk&, const SequenceTickBlockList::Entry&) noexcept;
	bool pushRecord(const SequenceTickRecord&) noexcept;

	// Message thread (the lock is for the thread that loads a file).
	CriticalSection sequencesLock;
	Array<Sequence*> roots;
	Array<Sequence*> known;       // every Sequence whose tickDriver is this
	std::atomic<bool> planDirty { false };
	int deliveryRate = 60;
	bool delivering = false;
	void timerCallback() override;

	JUCE_DECLARE_WEAK_REFERENCEABLE(SequenceTickDriver)
	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequenceTickDriver)
};
