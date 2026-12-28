/*
  ==============================================================================

    SequenceLayerTimelineManagerUI.h
    Created: 20 Nov 2016 2:18:18pm
    Author:  Ben Kuper

  ==============================================================================
*/

#pragma once

class SequenceLayerTimelineManagerUI :
	public BaseManagerUI<SequenceLayerManager, SequenceLayer, SequenceLayerTimeline>,
	public FileDragAndDropTarget
{
public:

	using Base = BaseManagerUI<SequenceLayerManager, SequenceLayer, SequenceLayerTimeline>;

	SequenceLayerTimelineManagerUI(SequenceLayerManager *_manager);
	~SequenceLayerTimelineManagerUI();

	SequenceLayerTimeline * createUIForItem(SequenceLayer * layer) override;

	void resized() override;

	// cmixer, tasks/0072: the same rows as the list of names are placed, and the same ones are left out.
	bool checkFilterForItem(SequenceLayerTimeline* ui) override;
	void resizedInternalContent(Rectangle<int>& r) override;
	void componentMovedOrResized(Component& c, bool wasMoved, bool wasResized) override;
	bool settingContent = false;

	using Base::newMessage;
	void newMessage(const BaseManager<SequenceLayer>::ManagerEvent& e) override;

	void addSelectableComponentsAndInspectables(Array<Component*>& selectables, Array<Inspectable*>& inspectables) override;

	virtual bool isInterestedInFileDrag(const StringArray& files) override;
	virtual void filesDropped(const StringArray& files, int x, int y) override;
};