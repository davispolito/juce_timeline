/*
  ==============================================================================

	TriggerFades.h

	cmixer: the fade in and fade out of a trigger with a length
	(docs/cmixer/trigger-blocks-plan.md). What a trigger fades, its shapes and its curves are
	kept and saved here. The send tick works the level out from a copy
	(cmixer/src/redis/SendTick.h); nothing here runs during playback.

  ==============================================================================
*/

#pragma once

class TriggerFades :
	public ControllableContainer
{
public:
	TriggerFades();
	~TriggerFades();

	/** Ease in starts slowly and ease out ends slowly, in time, for a fade out as well. */
	enum Shape { linear = 0, easeIn = 1, easeOut = 2, sCurve = 3, custom = 4 };

	FloatParameter* fadeIn;    // seconds on whole frames of the sequence, as the trigger's length
	FloatParameter* fadeOut;
	EnumParameter* inShape;
	EnumParameter* outShape;
	TargetParameter* target;   // what the fades scale; empty: the layer above the player

	/** Only while the shape is custom: the level (0 to 1) over the fade (0 to 1), left to right as on
		the timeline, so the fade out's falls. A new one starts as the preset it replaces. */
	std::unique_ptr<Automation> inCurve, outCurve;

	bool isUsed() const { return fadeIn->doubleValue() > 0 || fadeOut->doubleValue() > 0; }

	/** Fade in and out as they are used in a block of this length, in seconds: shrunk in proportion if
		they do not fit. */
	BlockTransitions::Fades fitted(double blockLength) const;
	/** The level the send tick works out (TableFade::levelAt), `at` seconds into a block of this length.
		For drawing it: the message thread only. */
	double levelAt(double at, double blockLength) const;

	/** How far a fade with a preset shape has come, 0 to 1, when `progress` (0 to 1) of its time is over. */
	static double presetProgress(Shape shape, double progress);

	/** What is saved, void when it is what a new trigger has. */
	var getSavedData();
	/** Everything as in a new trigger, then the data. */
	void loadSavedData(var data);

	void onContainerParameterChanged(Parameter* p) override;

	class Listener
	{
	public:
		virtual ~Listener() {}
		/** Called just before inCurve or outCurve is deleted. */
		virtual void fadeCurveGoes(Automation*) = 0;
	};
	ListenerList<Listener> listeners;

private:
	Shape inWas = linear, outWas = linear;   // before the last change
	var inDiscarded, outDiscarded;           // the custom curve a preset replaced, for an undo
	void shapeChanged(EnumParameter* shape, Shape& was, std::unique_ptr<Automation>& curve, var& discarded, bool falling);
	static void setKeys(Automation& curve, Shape preset, bool falling);

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TriggerFades)
};
