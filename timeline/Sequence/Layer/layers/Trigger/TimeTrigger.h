/*
  ==============================================================================

    TimeTrigger.h
    Created: 20 Nov 2016 3:18:20pm
    Author:  Ben Kuper

  ==============================================================================
*/

#pragma once

class TimeTrigger :
	public BaseItem
{
public:
	TimeTrigger(StringRef name = "Trigger");
	virtual ~TimeTrigger();

	FloatParameter * time;
	BoolParameter * isTriggered;
	FloatParameter * length;
	BoolParameter * canTrigger;
	bool triggerAtAnyTime;
	bool collisionState;
	enum SeekEvaluation { inheritSeek = -1, neverSeek = 0, playingSeek = 1, stoppedSeek = 2, alwaysSeek = 3 };
	EnumParameter* forwardSeek;
	EnumParameter* backwardSeek;

	//ui
	FloatParameter * flagY;

	/** cmixer: time and length sit on whole frames of the sequence, 1 / framesPerSecond apart. Every
		way of setting them goes through setValue, which rounds to the nearest frame from now on (a
		tie to the later one). A length above 0 keeps at least one frame here, so that the trigger
		keeps its end. Called again with another rate, a value nobody has set in between is rounded
		from what it was before the first rounding: 60, 10 and 60 again ends where it began.
		Returns true if the time or the length moved. */
	bool setFrameRate(int framesPerSecond);
	double getFrameRate() const { return time->unitSteps > 0 ? time->unitSteps : 60.0; }

	// Triggers as blocks (cmixer, docs/cmixer/trigger-blocks-plan.md).

	/** What a new trigger's length is until something better is known. */
	static constexpr double newLength = 2.0;
	/** A length nobody chose: it may still follow what the trigger is aimed at. */
	void giveLength(double seconds);
	bool hasGivenLength() const { return givenLength > 0 && length->doubleValue() == givenLength; }

	/** The visit of this trigger's length that goes on began with a jump into it while the sequence
		plays, or with an edit that put it under the playhead, not with its first frame. What
		restarts an animation is not run then (Davis, 2026-12-17). */
	bool begunByJump = false;
	/** Playback began inside this trigger's length, and the tick has started what it starts at the
		matching frame (SequenceTickDriver::StartedInside). Until its visit ends the message thread
		leaves that out. */
	bool startedByTick = false;

	/** Shown and used while the trigger has a length. */
	TriggerFades fades;

	/** For the icon on its block. */
	enum class Does { nothing, player, value, other };
	virtual Does whatItDoes() { return Does::nothing; }

	// Tick-driven sequences (cmixer, send tick step 2).

	/** Names this trigger in what the tick hands to the message thread. Never reused. */
	const std::uint64_t tickId;

	/** What of a trigger the tick sends by itself, on the tick of the trigger's frame, in place
		of the message thread: a token for the caller of SequenceTickDriver::advance, 0 for
		nothing. Asked on the thread that edits the trigger, when its layer publishes its list.
		Without a classifier every trigger answers 0 and everything it does runs on the message
		thread. */
	using TickEdgeClassifier = std::uint64_t (*)(TimeTrigger& trigger, void* context);
	static void setTickEdgeClassifier(TickEdgeClassifier classifier, void* context);
	virtual std::uint64_t getTickEdgeToken();

	void setMovePositionReferenceInternal() override;
	void setPosition(Point<float> targetTime) override;
	Point<float> getPosition() override;

	void addUndoableMoveAction(Array<UndoableAction *> &actions) override;

	virtual void trigger();
	virtual void triggerInternal() {}
	virtual void unTrigger();
	virtual void unTriggerInternal() {}
	virtual void exitedInternal(bool rewind) {}
	void setTriggerState(bool state, bool rewind = false);
	void updateTriggerState();
	virtual void setTimelineActive(bool active, bool evaluate, bool rewind = false);
	virtual void evaluateCurrentVisit() { updateTriggerState(); }
	virtual void dispatchConsequences(bool state);
	virtual bool replayForwardSeek() const { return false; }
	bool shouldEvaluateSeek(bool forward, bool playing, bool inherited) const;

	DECLARE_TYPE("TimeTrigger");

private:
	struct Rounded { double from = 0, to = -1; };   // to -1: never rounded
	Rounded roundedTime, roundedLength, roundedFadeIn, roundedFadeOut;
protected:
	double givenLength = 0;
};
