/*
  ==============================================================================

    TimeTriggerManagerUI.cpp
    Created: 10 Dec 2016 12:23:33pm
    Author:  Ben

  ==============================================================================
*/

TimeTriggerManagerUI::TimeTriggerManagerUI(TriggerLayerTimeline * _timeline, TimeTriggerManager * manager) :
	BaseManagerUI("Triggers", manager, false),
	timeline(_timeline),
	miniMode(false)
{
	addItemText = "Add Trigger";
	animateItemOnAdd = false;
	transparentBG = true;

	addItemBT->setVisible(false);

	noItemText = "To add triggers, double click here";

	manager->selectionManager->addSelectionListener(this);

	fadeReadout.setInterceptsMouseClicks(false, false);
	fadeReadout.setAlwaysOnTop(true);
	fadeReadout.setFont(12.f);
	fadeReadout.setJustificationType(Justification::centred);
	fadeReadout.setColour(Label::backgroundColourId, Colours::black.withAlpha(.85f));
	fadeReadout.setColour(Label::textColourId, YELLOW_COLOR);
	addChildComponent(fadeReadout);

	resizeOnChildBoundsChanged = false;
	addExistingItems();

	startTimer(200);   // what a host draws in its blocks, when that changes by itself
}

TimeTriggerManagerUI::~TimeTriggerManagerUI()
{
	stopTimer();
	manager->selectionManager->removeSelectionListener(this);
	if (InspectableSelector::getInstanceWithoutCreating()) InspectableSelector::getInstance()->removeSelectorListener(this);
}

void TimeTriggerManagerUI::timerCallback()
{
	if (!isShowing()) return;
	for (auto& ttui : itemsUI)
	{
		if (ttui->inspectable.wasObjectDeleted() || !ttui->isBlock) continue;
		const auto signature = manager->getBlockBodySignature(*ttui->item);
		if (signature == ttui->bodySignature) continue;
		ttui->bodySignature = signature;
		ttui->repaint();
	}
}

void TimeTriggerManagerUI::setMiniMode(bool value)
{
	if (miniMode == value) return;
	miniMode = value;

	for (auto& i : itemsUI) i->setInterceptsMouseClicks(!miniMode, !miniMode);
}

void TimeTriggerManagerUI::resized()
{
	updateContent();
}

void TimeTriggerManagerUI::updateContent()
{
	for (auto &ttui : itemsUI) placeTimeTriggerUI(ttui);
	stackTriggers();
}

void TimeTriggerManagerUI::stackTriggers()
{
	Array<TimeTriggerUI*> order;
	for (auto& ttui : itemsUI) if (!ttui->inspectable.wasObjectDeleted()) order.add(ttui);
	std::stable_sort(order.begin(), order.end(), [](TimeTriggerUI* a, TimeTriggerUI* b)
	{
		if (a->item->isSelected != b->item->isSelected) return b->item->isSelected;
		return a->item->time->floatValue() < b->item->time->floatValue();
	});
	for (auto* ttui : order) ttui->toFront(false);
	if (transformer != nullptr) transformer->toFront(false);
}


void TimeTriggerManagerUI::placeTimeTriggerUI(TimeTriggerUI * ttui)
{
	int tx = timeline->getXForTime(ttui->item->time->floatValue());
	float totalTime = timeline->item->sequence->totalTime->floatValue();
	int maxX = timeline->getXForTime(totalTime);
	int triggerWidth = 0;
	float length = ttui->item->length->floatValue();
	const double viewed = timeline->item->sequence->viewEndTime->doubleValue() - timeline->item->sequence->viewStartTime->doubleValue();
	ttui->pixelsPerSecond = viewed > 0 ? timeline->getWidth() / viewed : 0;
	if (length > 0.f)
	{
		const float end = ttui->item->time->floatValue() + length;
		triggerWidth = jmax(0, timeline->getXForTime(jmin(end, totalTime)) - tx);   // it ends with the sequence
		ttui->setBounds(ttui->layoutBlock(tx, triggerWidth, getWidth(), end > totalTime + .0005f).withHeight(getHeight()));
		ttui->resized();
		ttui->repaint();
		return;
	}
	ttui->showAsPoint();

	if (tx + ttui->labelWidth > maxX && tx <= maxX)
	{
		int diff = ttui->labelWidth - 1;
		tx -= diff;
		ttui->startXOffset = diff;
		ttui->flagXOffset = 0;
	}
	else
	{
		ttui->startXOffset = 0;
		ttui->flagXOffset = 0;
	}
	ttui->triggerWidth = triggerWidth;
	ttui->setBounds(tx, 0, ttui->labelWidth + triggerWidth + 1, getHeight());
	ttui->resized();
	ttui->repaint();
}

void TimeTriggerManagerUI::mouseDown(const MouseEvent & e)
{
	BaseManagerUI::mouseDown(e);

	if (e.eventComponent == this)
	{
		if (e.mods.isLeftButtonDown())
		{
			if (e.mods.isAltDown())
			{
				if (manager->managerFactory == nullptr || manager->managerFactory->defs.size() == 1)
				{
					float time = timeline->getTimeForX(getMouseXYRelative().x);
					manager->addTriggerAt(time, getMouseXYRelative().y * 1.f / getHeight());
				}
			}
		}
	}
}

void TimeTriggerManagerUI::mouseDoubleClick(const MouseEvent & e)
{
	if (miniMode) return;
	if (manager->managerFactory != nullptr && manager->managerFactory->defs.size() > 1) return;

	float time = timeline->getTimeForX(getMouseXYRelative().x);
	manager->addTriggerFromDoubleClick(time, getMouseXYRelative().y*1.f / getHeight());
}

void TimeTriggerManagerUI::showMenuAndAddItem(bool isFromAddButton, Point<int> mouseDownPos, std::function<void(TimeTrigger*)> callback)
{
	std::vector<TimeTriggerManager::BlockStart> starts;
	if (!isFromAddButton && !miniMode && manager->managerFactory == nullptr) manager->getBlockStarts(starts);
	if (starts.empty())
	{
		BaseManagerUI::showMenuAndAddItem(isFromAddButton, mouseDownPos, callback);
		return;
	}

	Component::SafePointer<TimeTriggerManagerUI> safe(this);
	const float time = timeline->getTimeForX(mouseDownPos.x);
	const float flagY = mouseDownPos.y * 1.f / jmax(1, getHeight());

	// The host's starts, in submenus by the names of their paths; the top level of a path is the first name.
	PopupMenu menu;
	menu.addItem(1, addItemText);
	addMenuExtraItems(menu, 2);
	menu.addSeparator();

	struct Node { std::vector<String> names; std::vector<std::unique_ptr<Node>> kids; int start = -1; };
	Node root;
	for (size_t i = 0; i < starts.size(); ++i)
	{
		Node* at = &root;
		for (auto& name : starts[i].path)
		{
			Node* next = nullptr;
			for (size_t k = 0; k < at->names.size(); ++k) if (at->names[k] == name) next = at->kids[k].get();
			if (next == nullptr) { at->names.push_back(name); at->kids.push_back(std::make_unique<Node>()); next = at->kids.back().get(); }
			at = next;
		}
		at->start = (int)i;
	}
	auto shared = std::make_shared<std::vector<TimeTriggerManager::BlockStart>>(starts);
	std::function<void(PopupMenu&, const Node&)> fill = [&](PopupMenu& into, const Node& node)
	{
		for (size_t k = 0; k < node.names.size(); ++k)
		{
			const Node& child = *node.kids[k];
			if (child.kids.empty() && child.start >= 0)
			{
				const int index = child.start;
				into.addItem(node.names[k], [safe, shared, index, time, flagY]
				{
					if (safe == nullptr) return;
					safe->manager->addTriggerWith(time, flagY, (*shared)[(size_t)index].prepare);
				});
			}
			else
			{
				PopupMenu sub;
				fill(sub, child);
				into.addSubMenu(node.names[k], sub);
			}
		}
	};
	fill(menu, root);

	menu.showMenuAsync(PopupMenu::Options(), [safe, mouseDownPos](int result)
	{
		if (safe == nullptr || result <= 0) return;   // the host's items have their own actions
		if (result == 1) safe->addItemFromMenu(false, mouseDownPos);
		else safe->handleMenuExtraItemsResult(result, 2);
	});
}

void TimeTriggerManagerUI::addItemFromMenu(bool isFromAddButton, Point<int> mouseDownPos)
{
	if (isFromAddButton || miniMode) return;

	float time = timeline->getTimeForX(mouseDownPos.x);
	manager->addTriggerAt(time, mouseDownPos.y*1.f / getHeight());
}

void TimeTriggerManagerUI::addItemFromMenu(TimeTrigger* t, bool, Point<int> mouseDownPos)
{
	float time = timeline->getTimeForX(mouseDownPos.x);
	t->time->setValue(time);
	t->flagY->setValue(mouseDownPos.y * 1.f / getHeight());
	manager->addItem(t);
}

void TimeTriggerManagerUI::addItemUIInternal(TimeTriggerUI * ttui)
{
	ttui->addTriggerUIListener(this);
}

void TimeTriggerManagerUI::removeItemUIInternal(TimeTriggerUI * ttui)
{
	ttui->removeTriggerUIListener(this);
}

void TimeTriggerManagerUI::timeTriggerMouseDown(TimeTriggerUI* ttui, const MouseEvent& e)
{
	snapTimes.clear();
	if (getSnapTimesFunc != nullptr) getSnapTimesFunc(&snapTimes);
}

void TimeTriggerManagerUI::timeTriggerDragged(TimeTriggerUI * ttui, const MouseEvent & e)
{
	if (miniMode) return;

	float diffTime = timeline->getTimeForX(e.getOffsetFromDragStart().x, false);
	float length = ttui->lengthAtMouseDown;
	Point<float> offset(0.f, 0.f);

	if (e.mods.isAltDown() && manager->selectionManager->currentInspectables.size() >= 2)
	{
		ttui->item->scalePosition(Point<float>(diffTime, 0), true);
		return;
	}
	else if (ttui->draggingLength)
	{
		// The end is taken where it is drawn, also when the length itself goes on past the sequence's.
		const float drawn = timeline->item->sequence->totalTime->floatValue() - ttui->timeAtMouseDown;
		if (diffTime != 0) length = jmin(length, jmax(0.f, drawn));
		if (e.mods.isShiftDown() || timeline->item->sequence->autoSnap->boolValue())
			length = timeline->item->sequence->getClosestSnapTimeFor(snapTimes, ttui->timeAtMouseDown + length + diffTime) - ttui->timeAtMouseDown;
		else
			length += diffTime;
	}
	else
	{
		offset.y = (e.mods.isAltDown() || e.mods.isCtrlDown() || e.mods.isShiftDown()) ? 0.f : e.getDistanceFromDragStartY() * 1.0f / (getHeight() - 20);
		if (e.mods.isShiftDown() || timeline->item->sequence->autoSnap->boolValue())
		{
			float targetTime = timeline->item->sequence->getClosestSnapTimeFor(snapTimes, ttui->item->movePositionReference.x + diffTime);
			offset.x = targetTime - ttui->item->movePositionReference.x;
		}
		else offset.x = diffTime;
		if (e.mods.isCtrlDown()) length -= offset.x;
	}
	ttui->item->movePosition(offset, true);
	ttui->item->length->setValue(jmax(0.f, length));
}

void TimeTriggerManagerUI::timeTriggerTimeChanged(TimeTriggerUI * ttui)
{
	placeTimeTriggerUI(ttui);
}

void TimeTriggerManagerUI::timeTriggerDeselected(TimeTriggerUI* ttui)
{
	placeTimeTriggerUI(ttui);
	stackTriggers();
}

void TimeTriggerManagerUI::timeTriggerFadeDragged(TimeTriggerUI* ttui, TriggerFadeHandle* handle)
{
	fadeReadout.setVisible(handle != nullptr);
	if (handle == nullptr) return;

	const String text = ttui->fadeText(handle == &ttui->fadeInHandle);
	fadeReadout.setText(text, dontSendNotification);
	const auto block = getLocalArea(ttui, ttui->flagRect), at = getLocalArea(ttui, handle->getBounds());
	const int width = juce::GlyphArrangement::getStringWidthInt(fadeReadout.getFont(), text) + 14, height = 16;
	// Above the block, below it, or, in a low layer, over it beside the handle.
	const int y = block.getY() >= height + 1 ? block.getY() - height - 1 : block.getBottom() + 1 + height <= getHeight() ? block.getBottom() + 1 : block.getY() + 2;
	const bool over = y == block.getY() + 2;
	const int x = !over ? at.getCentreX() - width / 2 : at.getRight() + 4 + width <= getWidth() ? at.getRight() + 4 : at.getX() - 4 - width;
	fadeReadout.setBounds(jlimit(0, jmax(0, getWidth() - width), x), y, width, height);
}

void TimeTriggerManagerUI::selectionEnded(Array<Component*> selectedComponents)
{
	if(InspectableSelector::getInstanceWithoutCreating()) InspectableSelector::getInstance()->removeSelectorListener(this);
	if (selectedComponents.size() == 0) timeline->item->selectThis();
}
