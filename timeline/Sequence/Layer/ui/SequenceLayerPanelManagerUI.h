/*
  ==============================================================================

    SequenceLayerPanelManagerUI.h
    Created: 28 Oct 2016 8:15:41pm
    Author:  bkupe

  ==============================================================================
*/

#pragma once

class SequenceLayerPanelManagerUI :
	public BaseManagerUI<SequenceLayerManager, SequenceLayer, SequenceLayerPanel>
{
public:
	using Base = BaseManagerUI<SequenceLayerManager, SequenceLayer, SequenceLayerPanel>;

	SequenceLayerPanelManagerUI(SequenceLayerManager *_manager);
	~SequenceLayerPanelManagerUI();

	SequenceLayerPanel * createUIForItem(SequenceLayer * layer) override;

    void addItemFromMenu(SequenceLayer* item, bool, Point<int>) override;

	// cmixer, tasks/0072: a row that a host folds away is not placed, the + offers the host's own entries, and a row is
	// dropped by the rows that are shown.
	bool checkFilterForItem(SequenceLayerPanel* ui) override;
	void resizedInternalContent(Rectangle<int>& r) override;
	void componentMovedOrResized(Component& c, bool wasMoved, bool wasResized) override;
	bool settingContent = false;
	void showMenuAndAddItem(bool isFromAddButton, Point<int> mouseDownPos, std::function<void(SequenceLayer*)> callback) override;
	int getDropIndexForPosition(Point<int> localPosition) override;

	using Base::newMessage;
	void newMessage(const BaseManager<SequenceLayer>::ManagerEvent& e) override;

	/** The menu of the +: the host's entries in sub-menus (ids from 1000, in the order of `entries`), then the layer types. */
	PopupMenu getAddMenu(const Array<SequenceLayerManager::AddEntry>& entries);
};
