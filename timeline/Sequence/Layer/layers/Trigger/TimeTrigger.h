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
};
