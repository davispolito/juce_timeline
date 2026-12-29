/*
  ==============================================================================

    TimeTriggerManagerUI.h
    Created: 10 Dec 2016 12:23:33pm
    Author:  Ben

  ==============================================================================
*/

#pragma once

class TimeTriggerManagerUI :
	public BaseManagerUI<TimeTriggerManager, TimeTrigger, TimeTriggerUI>,
	public TimeTriggerUI::TimeTriggerUIListener,
	public InspectableSelectionManager::Listener,
	public InspectableSelector::SelectorListener,
	private Timer
{
public:
	TimeTriggerManagerUI(TriggerLayerTimeline * timeline, TimeTriggerManager * manager);
	~TimeTriggerManagerUI();

	TriggerLayerTimeline * timeline;
	std::unique_ptr<TimeTriggerMultiTransformer> transformer;

	bool miniMode;

	Array<float> snapTimes;
	std::function<void(Array<float>*)> getSnapTimesFunc;


	void setMiniMode(bool value);

	void resized() override;
	void updateContent();
	/** A later trigger lies over an earlier one, so that every start can be seen and taken; the selected ones on top. */
	void stackTriggers();

	void placeTimeTriggerUI(TimeTriggerUI *);

	void mouseDown(const MouseEvent &e) override;
	void mouseDoubleClick(const MouseEvent &e) override;

	using BaseManagerUI<TimeTriggerManager, TimeTrigger, TimeTriggerUI>::showMenuAndAddItem;
	/** The menu of a free place: "Add Trigger", and what the host offers to start a block with (TimeTriggerManager::getBlockStarts). */
	void showMenuAndAddItem(bool isFromAddButton, Point<int> mouseDownPos, std::function<void(TimeTrigger*)> callback) override;
	void addItemFromMenu(bool, Point<int> mouseDownPos) override;
	void addItemFromMenu(TimeTrigger* t, bool, Point<int> mouseDownPos) override;
	void addItemUIInternal(TimeTriggerUI * ttui) override;
	void removeItemUIInternal(TimeTriggerUI * ttui) override;
	
	void timeTriggerMouseDown(TimeTriggerUI* ttui, const MouseEvent& e) override;
	void timeTriggerDragged(TimeTriggerUI * ttui, const MouseEvent &e) override;
	void timeTriggerTimeChanged(TimeTriggerUI* ttui) override;
	void timeTriggerDeselected(TimeTriggerUI * ttui) override;
	/** Says how long the fade is, beside its handle: the block is too small for it. */
	void timeTriggerFadeDragged(TimeTriggerUI* ttui, TriggerFadeHandle* handle) override;
	Label fadeReadout;


	void selectionEnded(Array<Component *> selectedComponents) override;

private:
	void timerCallback() override;
};