/*
  ==============================================================================

    SequenceLayerPanelManagerUI.cpp
    Created: 28 Oct 2016 8:15:41pm
    Author:  bkupe

  ==============================================================================
*/

SequenceLayerPanelManagerUI::SequenceLayerPanelManagerUI(SequenceLayerManager * _manager) :
	BaseManagerUI<SequenceLayerManager, SequenceLayer, SequenceLayerPanel>("SequenceLayers", _manager)
{
	viewport.setScrollBarsShown(false, false, true, false);
	animateItemOnAdd = false;
	addExistingItems();
}

SequenceLayerPanelManagerUI::~SequenceLayerPanelManagerUI()
{
}



SequenceLayerPanel * SequenceLayerPanelManagerUI::createUIForItem(SequenceLayer * layer)
{
	return layer->getPanel();
}

void SequenceLayerPanelManagerUI::addItemFromMenu(SequenceLayer* item, bool fromAddButton, Point<int> pos)
{
    BaseManagerUI::addItemFromMenu(item, fromAddButton, pos);
    item->addDefaultContent();
}

bool SequenceLayerPanelManagerUI::checkFilterForItem(SequenceLayerPanel* ui)
{
	// A folded row is not placed, and the scroll that shows and hides rows (updateItemVisibility) leaves it alone.
	return Base::checkFilterForItem(ui) && !ui->item->isRowHidden();
}

void SequenceLayerPanelManagerUI::resizedInternalContent(Rectangle<int>& r)
{
	const ScopedValueSetter<bool> guard(settingContent, true); // the height set below is not a reason to lay out again
	Base::resizedInternalContent(r);

	// The height of the list is where the last row that is shown ends: a row that is folded away keeps the place it had.
	if (useViewport && defaultLayout == VERTICAL)
	{
		int bottom = 0;
		for (auto* ui : itemsUI) if (ui != nullptr && !ui->item->isRowHidden()) bottom = jmax(bottom, ui->getBottom());
		container.setSize(getWidth(), bottom);
	}
}

void SequenceLayerPanelManagerUI::componentMovedOrResized(Component& c, bool wasMoved, bool wasResized)
{
	if (settingContent && &c == &container) return;
	Base::componentMovedOrResized(c, wasMoved, wasResized);
}

PopupMenu SequenceLayerPanelManagerUI::getAddMenu(const Array<SequenceLayerManager::AddEntry>& entries)
{
	PopupMenu menu;

	StringArray subMenus;
	for (auto& e : entries) subMenus.addIfNotAlreadyThere(e.subMenu);
	for (auto& name : subMenus)
	{
		PopupMenu sub;
		for (int i = 0; i < entries.size(); ++i)
			if (entries.getReference(i).subMenu == name) sub.addItem(1000 + i, entries.getReference(i).name);
		menu.addSubMenu(name, sub);
	}

	menu.addSeparator();
	const PopupMenu types = manager->factory.getMenu();
	for (PopupMenu::MenuItemIterator it(types); it.next();) menu.addItem(it.getItem());
	return menu;
}

void SequenceLayerPanelManagerUI::showMenuAndAddItem(bool isFromAddButton, Point<int> mouseDownPos, std::function<void(SequenceLayer*)> callback)
{
	Array<SequenceLayerManager::AddEntry> entries;
	if (manager->getAddEntries != nullptr) entries = manager->getAddEntries();

	// Nothing of the host's to offer: the plain menu, as before.
	if (entries.isEmpty())
	{
		Base::showMenuAndAddItem(isFromAddButton, mouseDownPos, callback);
		return;
	}

	Component::SafePointer<SequenceLayerPanelManagerUI> safeThis(this);
	getAddMenu(entries).showMenuAsync(PopupMenu::Options(), [safeThis, entries, isFromAddButton, mouseDownPos, callback](int result)
		{
			if (safeThis == nullptr || result <= 0) return;

			if (result >= 1000)
			{
				const int index = result - 1000;
				if (index < entries.size() && entries.getReference(index).create != nullptr) entries.getReference(index).create();
				return;
			}

			if (SequenceLayer* item = safeThis->manager->factory.createFromMenuResult(result))
			{
				safeThis->addItemFromMenu(item, isFromAddButton, mouseDownPos);
				if (callback != nullptr) callback(item);
			}
		});
}

int SequenceLayerPanelManagerUI::getDropIndexForPosition(Point<int> localPosition)
{
	// As the plain one, over the rows that are shown: a row that is folded away has no place on the screen to be dropped by.
	for (int i = 0; i < itemsUI.size(); ++i)
	{
		SequenceLayerPanel* ui = itemsUI[i];
		if (ui == nullptr || ui->item->isRowHidden()) continue;
		if (localPosition.y < getLocalArea(ui, ui->getLocalBounds()).getCentreY()) return i;
	}

	return -1;
}

void SequenceLayerPanelManagerUI::newMessage(const BaseManager<SequenceLayer>::ManagerEvent& e)
{
	Base::newMessage(e);

	if (e.type == BaseManager<SequenceLayer>::ManagerEvent::NEEDS_UI_UPDATE)
	{
		// The host grouped, folded or coloured rows anew (rowsChanged): every row lays out again.
		for (auto* ui : itemsUI) if (ui != nullptr) { ui->resized(); ui->repaint(); }
		resized();
	}
}
