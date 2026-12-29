/*
  ==============================================================================

    SequenceLayerTimelineManagerUI.cpp
    Created: 20 Nov 2016 2:18:18pm
    Author:  Ben Kuper

  ==============================================================================
*/

#include "JuceHeader.h"
#include "../layers/video/VideoFileHelpers.h"

SequenceLayerTimelineManagerUI::SequenceLayerTimelineManagerUI(SequenceLayerManager * _manager) :
	BaseManagerUI<SequenceLayerManager, SequenceLayer, SequenceLayerTimeline>("Layers", _manager)
{
	addItemBT->setVisible(false);
	animateItemOnAdd = false;
	addExistingItems();
}

SequenceLayerTimelineManagerUI::~SequenceLayerTimelineManagerUI()
{
}

SequenceLayerTimeline * SequenceLayerTimelineManagerUI::createUIForItem(SequenceLayer * layer)
{
	return layer->getTimelineUI();
}

void SequenceLayerTimelineManagerUI::resized()
{
	BaseManagerUI::resized();

}

bool SequenceLayerTimelineManagerUI::checkFilterForItem(SequenceLayerTimeline* ui)
{
	return Base::checkFilterForItem(ui) && !ui->item->isRowHidden();
}

void SequenceLayerTimelineManagerUI::resizedInternalContent(Rectangle<int>& r)
{
	const ScopedValueSetter<bool> guard(settingContent, true); // the height set below is not a reason to lay out again
	Base::resizedInternalContent(r);

	// Where the last row that is shown ends, as in the list of names, so that the two scroll alike.
	if (useViewport && defaultLayout == VERTICAL)
	{
		int bottom = 0;
		for (auto* ui : itemsUI) if (ui != nullptr && !ui->item->isRowHidden()) bottom = jmax(bottom, ui->getBottom());
		container.setSize(getWidth(), bottom);
	}
}

void SequenceLayerTimelineManagerUI::componentMovedOrResized(Component& c, bool wasMoved, bool wasResized)
{
	if (settingContent && &c == &container) return;
	Base::componentMovedOrResized(c, wasMoved, wasResized);
}

void SequenceLayerTimelineManagerUI::newMessage(const BaseManager<SequenceLayer>::ManagerEvent& e)
{
	Base::newMessage(e);

	if (e.type == BaseManager<SequenceLayer>::ManagerEvent::NEEDS_UI_UPDATE)
	{
		for (auto* ui : itemsUI) if (ui != nullptr) { ui->resized(); ui->repaint(); }
		resized();
	}
}

void SequenceLayerTimelineManagerUI::addSelectableComponentsAndInspectables(Array<Component*>& selectables, Array<Inspectable*>& inspectables)
{
	for (auto& i : itemsUI)
	{
		if (i->isVisible() && !i->item->isUILocked->boolValue())
		{
			i->addSelectableComponentsAndInspectables(selectables, inspectables);
		}
	}

}

bool SequenceLayerTimelineManagerUI::isInterestedInFileDrag(const StringArray& files)
{
	for (int i = 0; i < files.size(); ++i)
	{
		const String lower = files[i].toLowerCase();
		if (lower.endsWith("mp3") || lower.endsWith("wav") || lower.endsWith("aiff")) return true;

		if (VideoFileHelpers::isVideoOrImageFile(files[i])) return true;
	}

	return false;
}

void SequenceLayerTimelineManagerUI::filesDropped(const StringArray& files, int x, int y)
{
	for (int i = 0; i < files.size(); ++i)
	{
		manager->fileDropped(files[i]);
	}
}
