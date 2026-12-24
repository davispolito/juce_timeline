/*
  ==============================================================================

	TriggerFadeUI.h

	cmixer: what a trigger's block needs to edit its fades on the timeline
	(docs/cmixer/trigger-blocks-plan.md, step 3).

  ==============================================================================
*/

#pragma once

/** Sits where a fade is full, at the top of the block. */
class TriggerFadeHandle :
	public Component
{
public:
	static constexpr int size = 10;
	TriggerFadeHandle();
	void paint(Graphics& g) override;
};

/** The curve editor of lanes, for a fade's custom curve, in a box beside the block. It goes when the
	curve does. */
class TriggerFadeCurveEditor :
	public Component,
	public TriggerFades::Listener
{
public:
	TriggerFadeCurveEditor(TriggerFades& fades, bool incoming);
	~TriggerFadeCurveEditor();

	/** Opens one that points at `area` of `beside`, a part of the window. Does nothing without a custom curve. */
	static void open(TriggerFades& fades, bool incoming, Component& beside, Rectangle<int> area);

	std::unique_ptr<AutomationUI> curveUI;

	void paint(Graphics& g) override;
	void resized() override;
	void fadeCurveGoes(Automation* curve) override;

private:
	TriggerFades* fades;   // null when it is gone
	Automation* curve;
	const String title;
	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TriggerFadeCurveEditor)
};
