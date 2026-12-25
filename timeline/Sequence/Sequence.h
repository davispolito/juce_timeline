/*
  ==============================================================================

    Sequence.h
    Created: 28 Oct 2016 8:13:19pm
    Author:  bkupe

  ==============================================================================
*/

#pragma once

#include <deque>

#include <cstdint>

#include "SequenceTransport.h"
#include "SequenceTick.h"

class SequenceLayerManager;
class SequenceTickDriver;
class TimeCueManager;
class TimeCue;

class Sequence :
	public BaseItem,
	public Thread,
	public AudioIODeviceCallback,
	public EngineListener
{
public:
	Sequence();
	virtual ~Sequence();

	std::unique_ptr<TimeCueManager> cueManager;
	std::unique_ptr<SequenceLayerManager> layerManager;

	BoolParameter * startAtLoad;
	FloatParameter * totalTime;
	FloatParameter * currentTime;
	BoolParameter* includeCurrentTimeInSave;
	FloatParameter * playSpeed;
	BoolParameter * loopParam;
	IntParameter * fps;
	BoolParameter* autoSnap;

	enum EvaluateMode { NEVER, ONLY_PLAYING, ONLY_NOT_PLAYING, ALWAYS };
	EnumParameter* evaluateOnSeek;

	FloatParameter* bpmPreview;
	IntParameter * beatsPerBar;


	Trigger * playTrigger;
	Trigger * pauseTrigger;
	Trigger * stopTrigger;
	Trigger * finishTrigger;
	Trigger * togglePlayTrigger;
	Trigger * prevCue;
	Trigger*  nextCue;

	BoolParameter * isPlaying;

    AudioDeviceManager * currentManager;
    
	double hiResAudioTime;
	// False while a play or pause is being applied, so one sequence cannot
	// keep advancing while the next one is still being stopped or started.
	std::atomic<bool> audioClockArmed { false };

	double sampleRate;

	// Written by the message thread while it delivers a time change, read by whichever
	// thread moves the playhead (the Sequence thread or the tick).
	std::atomic<bool> isSeeking;
	enum class TimeChangeKind { Automatic, Playback, Seek, Loop, Cue };
	struct TimeChange
	{
		double previousTime, currentTime;
		TimeChangeKind kind;
		bool playing, evaluateSkippedData;
		std::uint64_t revision;
		// Made by deliverTickUpdates for what the tick did. The triggers the tick crossed reach
		// the message thread through SequenceTickDriver, not through this change.
		bool fromTick = false;
	};
	std::atomic<std::uint64_t> transportRevision { 0 };

	//Playback
	double prevTime;
	//double timeAtSetTime;
	double millisAtSetTime;
	std::uint64_t playbackClockRevision;
	std::uint64_t threadClockRevision = 0;   // cmixer, under sequenceTimeLock: what the Sequence thread's next frame was worked out from
	double targetTime;
	float prevSpeed;

	//UI
	const float minSequenceTime = 1; //in seconds
	FloatParameter * viewStartTime;
	FloatParameter * viewEndTime;
	FloatParameter* minViewTime;
	enum class ViewFollowMode { Never, PlayingOnly, PlayingAndCues, Always };
	EnumParameter* viewFollowTime;
	float followViewRange = 30;
	bool isFollowingPlayback() const;
	void followTimeChange(const TimeChange& change);
	bool isBeingEdited;

	CriticalSection sequenceTimeLock;

	// Tick-driven mode (cmixer). Off by default: the Sequence then plays on its own thread
	// (run) as it always did, and nothing below is used.
	//
	// When on, a change of play state starts no thread. A clock outside the Sequence calls
	// advanceToOutputFrame once per output frame, from one thread (a real-time thread: the
	// call takes no lock it could wait on, allocates nothing and posts no message). The
	// message thread picks the new position up from a flag, on a timer of its own, and
	// then notifies the listeners that stay there (layers, cues, the editor).
	//
	// The owner of that clock must stop calling before the Sequence is cleared or deleted.

	/** Message thread. Switching while the Sequence plays hands playback over at the
		current position. */
	void setTickDriven(bool shouldBeTickDriven);
	bool isTickDriven() const noexcept { return tickDriven.load(); }

	/** Message thread. Declared for the audio and timecode clocks; until those exist every
		source is advanced from the tick's own count. */
	void setClockSource(SequenceClockSource source);

	/** What one call of advanceToOutputFrame did. Frames are sequence frames
		(SequenceTransport.h); seconds = frame / framesPerSecond. */
	struct TickAdvance
	{
		bool tickDriven = false;   // false: the Sequence is thread-driven and the call did nothing
		bool playing = false;
		bool reanchored = false;   // this call took a new anchor: play, seek, cue, fps or speed change
		bool moved = false;        // the position changed on this call
		bool looped = false;       // it wrapped at an end (loop on)
		bool finished = false;     // it reached an end (loop off); said once
		bool started = false;      // playback starts at this position on this call: play, or a nested sequence put somewhere by its parent
		bool began = false;        // it went from not playing to playing on this call: play after stop or pause, or a parent's block begins to play it
		bool nested = false;       // the position came from a parent's sequence block (advanceNested)
		int direction = 1;         // of travel: 1, -1, or 0 for speed 0
		std::int64_t previousFrame = 0, frame = 0;
		double previousSeconds = 0.0, seconds = 0.0;
		double framesPerSecond = 1.0;
		std::uint64_t revision = 0;
		SequenceClockSource source = SequenceClockSource::Tick;
	};

	/** The tick's thread only; in place of one turn of the loop in run(). The position is
		worked out in whole numbers from the anchor: one sequence frame per
		outputFramesPerSecond / fps output frames. Stores currentTime, reports loop and end
		to the caller, and sets a flag for the message thread. Never waits: if the message
		thread happens to hold a lock on currentTime, the store is made on a later call. */
	TickAdvance advanceToOutputFrame(std::int64_t outputFrame, int outputFramesPerSecond = 60);

	/** Message thread. Notifies listeners of what the tick did since the last call: one time
		change for all frames gone by (a Loop change if it wrapped), then the finish trigger if
		it reached the end. Called by the Sequence's own timer while it plays; may also be
		called directly. Returns whether there was anything to deliver. */
	bool deliverTickUpdates();
	int tickDeliveryRate = 60;   // calls per second by the Sequence's timer; 0: no timer, the owner of the tick calls

	/** Any thread, never waits. The state and source last requested and the anchor as the
		tick stamped it. False when the read collided with a write (try again later). */
	bool tryGetTransportRecord(SequenceTransportRecord& record) const noexcept { return transport.tryRead(record); }

	SequenceTransport transport;

	// Triggers and nested sequences from the tick (cmixer, send tick step 2). SequenceTickDriver
	// walks the Sequences, parents first; see SequenceTickDriver.h.

	/** Where the tick finds this Sequence. Cleared, and walks in progress waited for, in clearItem. */
	std::shared_ptr<SequenceTickNode> tickNode;

	/** The trigger lists and block lists of this Sequence's layers as last published. */
	SequenceTickSlot<SequenceTickContent> tickContent;
	CriticalSection tickContentLock;   // writers among themselves; the tick never takes it

	/** The thread that edited a layer: gathers the layers' lists and publishes them. Does nothing
		while the Sequence is thread-driven. */
	void publishTickContent();
	/** Asks every layer for a fresh list, then publishTickContent. */
	void republishTickLists();
	/** A sequence block was added, removed or given another target: the driver orders its walk anew. */
	void tickGraphChanged();

	/** Message thread. The driver that walks this Sequence; it then also delivers to the message thread. */
	SequenceTickDriver* tickDriver = nullptr;

	/** What a parent's sequence block asks of a nested Sequence on one tick. */
	struct TickNestedRequest
	{
		std::uint64_t blockId = 0;
		std::int64_t blockTurn = 0;        // turns of the block's own loop (LayerBlock::loopLength)
		float blockStart = 0, blockCoreLength = 0;
		double relativeSeconds = 0.0;      // parent time - block start, inside the block's core length
		double offsetSeconds = 0.0;        // SequenceBlock::sequenceStartOffset
		double startTolerance = 0.0, offsetTolerance = 0.0;   // how exactly the two float parameters hold their value, in seconds
		int parentDirection = 1;
		bool parentJumped = false;         // the parent was put somewhere else on this tick (seek, loop, play)
	};

	/** The tick's thread only; in place of advanceToOutputFrame while a parent's block plays this
		Sequence. time = offset + relative x play speed, at this Sequence's own whole frames. It loops if
		loop is on and otherwise stays at its end. `started` says the parent put it somewhere else. */
	TickAdvance advanceNested(std::int64_t outputFrame, const TickNestedRequest& request);
	/** The tick's thread only: no block plays this Sequence any more; it stays where it is. */
	void releaseNested(std::int64_t outputFrame);

	/** Message thread. A parent's block starts or stops playing this Sequence: isPlaying follows
		for the layers that stay on the message thread, and the tick does not let it run by itself. */
	void setNestedPlayHolder(void* holder, bool holding);
	Array<void*> nestedPlayHolders;
	bool playingForParent = false;     // under sequenceTimeLock

	/** Message thread. What the tick queued for an anchor older than this is not dispatched: a seek came after it. */
	std::uint64_t tickStaleBefore = 0;
	void tickSeekBarrier();

	std::uint32_t tickPlayStarts = 0, tickSeekMoves = 0;   // under sequenceTimeLock; published in the record

	struct TickTriggerState   // the tick's thread only (SequenceTickDriver)
	{
		SequenceTickCursor cursor;
		std::uint32_t seekMovesSeen = 0;
		std::uint64_t serial = 0;         // counts this Sequence's advances that crossed something
	};
	TickTriggerState tickTriggers;

	struct TickNestedState    // the tick's thread only
	{
		bool active = false;              // a block played this Sequence on the last walk
		TickNestedRequest last;
		std::int64_t turn = 0;            // turns of this Sequence's own loop
		std::int32_t fps = 0;
		double speed = 0.0;
		bool loop = false;

		// One walk: the block that asks for this Sequence, and whether the walk has been here.
		std::uint64_t requestWalk = 0, walkedAt = 0;
		TickNestedRequest request;
		const SequenceTickBlockList::Entry* requestEntry = nullptr;
	};
	TickNestedState tickNested;

	virtual void clearItem() override;

	void setCurrentTime(double time, bool forceOverPlaying = true, bool seekMode = false,
		TimeChangeKind kind = TimeChangeKind::Automatic);
	void parameterValueChangedWithValue(Parameter*, const var&) override;

	void handleCueAction(TimeCue* cue, TimeCue* originCue = nullptr);

	int getFrameForTime(double time, bool forceDirection = false, bool forcePrev = true);
	double getTimeForFrame(double frame);
	double getNextFrameTimeForTime(double time);
	double getPrevFrameTimeForTime(double time);

	void setBeingEdited(bool value);

	void selectAllItemsBetween(float start, float end);
	void removeAllItemsBetween(float start, float end);
	void removeTimespan(float start, float end);
	void insertTimespan(float start, float length);

	virtual void getSnapTimes(Array<float>* arrayToFill, float start = 0, float end = -1, const Array<float> &excludeValues = Array<float>());
	virtual float getClosestSnapTimeFor(Array<float> snapTimes, float t);

	virtual bool paste() override;

	void setAudioDeviceManager(AudioDeviceManager * am);
	virtual void updateSampleRate();

	// Inherited via AudioIODeviceCallback
	virtual void audioDeviceIOCallbackWithContext(const float* const* inputChannelData,
		int numInputChannels,
		float* const* outputChannelData,
		int numOutputChannels,
		int numSamples,
		const AudioIODeviceCallbackContext& context) override;

	virtual void audioDeviceAboutToStart(AudioIODevice * device) override;
	virtual void audioDeviceStopped() override;

	virtual bool timeIsDrivenByAudio();
	
	virtual void onContainerParameterChangedInternal(Parameter*) override;
	virtual void onContainerTriggerTriggered(Trigger*) override;
	virtual void onControllableStateChanged(Controllable* c) override;

	virtual void parameterControlModeChanged(Parameter* p) override;

	virtual bool handleRemoteControlData(Controllable* c, const juce::OSCMessage& m, const juce::String& cliendId) override;

	virtual String getPanelName() const;
	
	virtual void run() override;

	virtual void fileLoaded() override;
	virtual void handleStartAtLoad();

	virtual var getJSONData(bool includeNonOverriden = false) override;
	virtual void loadJSONDataInternal(var data) override;

	DECLARE_TYPE("Sequence");

	class SequenceListener
	{
	public:
		virtual ~SequenceListener() {}
		virtual void sequencePlayStateChanged(Sequence *) {}
		virtual void sequenceCurrentTimeChanged(Sequence *, float /*prevTime*/, bool /*evaluateSkippedData*/) {}
		virtual void sequenceTimeChanged(Sequence* s, const TimeChange& change)
		{ sequenceCurrentTimeChanged(s, (float)change.previousTime, change.evaluateSkippedData); }
		virtual void sequenceFinished(Sequence*) {}
		virtual void sequenceLooped(Sequence *) {}
		virtual void sequencePlaySpeedChanged(Sequence*) {}
		virtual void sequencePlayDirectionChanged(Sequence*) {}
		virtual void sequenceTotalTimeChanged(Sequence *) {}
		virtual void sequenceMasterAudioModuleChanged(Sequence *) {}
		virtual void sequenceEditingStateChanged(Sequence *) {}
	};

	DECLARE_INSPECTACLE_CRITICAL_LISTENER(Sequence, sequence);
	DECLARE_ASYNC_EVENT(Sequence, Sequence, sequence, ENUM_LIST(EDITING_STATE_CHANGED, PLAY_STATE_CHANGED), EVENT_NO_CHECK);

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Sequence)
	void deliverTimeChange(const TimeChange&);
	// Changes made off the message thread, until that thread has heard of them. setTickDriven
	// delivers the rest itself: what the playback thread crossed is not the tick's to find.
	CriticalSection waitingChangesLock;
	std::deque<TimeChange> waitingChanges;
	bool deliverWaitingChange();
	const TimeChange* pendingTimeChange = nullptr;
	const TimeChange* deliveredTimeChange = nullptr;

	// Tick-driven mode, internals.
	std::atomic<bool> tickDriven { false };
	std::atomic<bool> tickUpdatePending { false };   // set by the tick, cleared by deliverTickUpdates

	// Writes the transport record from the parameters. reanchor: the position was set from
	// outside the tick, so the tick must count from it anew.
	void publishTransport(bool reanchor);
	SequenceTransportRecord requestedTransport;       // the record last published; under sequenceTimeLock

	bool storeTickTime(double seconds, std::uint64_t revision);

	struct TickState   // the tick's thread only
	{
		SequenceTransportRecord record;   // the last consistent read
		SequenceTickPosition position;    // anchor and position; what the tick publishes
		std::int64_t elapsed = 0;         // sequence frames counted from the anchor
		std::uint32_t playStartsSeen = 0;
		bool hasAnchor = false;
		bool finished = false;            // at the end with loop off, until the next anchor
		bool storePending = false;        // currentTime could not be stored without waiting
	};
	TickState tick;

	struct TickDelivery   // the message thread only
	{
		std::uint64_t revision = 0, loops = 0, finishes = 0, jumps = 0;
		double seconds = 0.0;
		bool hasDelivered = false;
	};
	TickDelivery tickDelivered;

	class TickDeliveryTimer;
	std::unique_ptr<TickDeliveryTimer> tickDeliveryTimer;
	void startTickDelivery();

};
