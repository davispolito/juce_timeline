/*
  ==============================================================================

	TimeTriggerUI.cpp
	Created: 10 Dec 2016 11:57:16am
	Author:  Ben

  ==============================================================================
*/

TimeTriggerUI::TimeTriggerUI(TimeTrigger * _tt) :
	BaseItemUI<TimeTrigger>(_tt, Direction::NONE),
	startXOffset(0),
	flagXOffset(0)
{
	labelWidth = 0;
	triggerWidth = 0;
	dragAndDropEnabled = false; //avoid default behavior

	autoDrawContourWhenSelected = false;
	setName(_tt->niceName);

	lockUI.reset(item->isUILocked->createToggle(ImageCache::getFromMemory(OrganicUIBinaryData::padlock_png, OrganicUIBinaryData::padlock_pngSize)));
	addAndMakeVisible(lockUI.get());

	removeBT->setVisible(item->isSelected);
	enabledBT->setVisible(item->isSelected);
	lockUI->setVisible(item->isSelected);
	itemColorUI->setVisible(item->isSelected);

	updateSizeFromName();

}

TimeTriggerUI::~TimeTriggerUI()
{
}

void TimeTriggerUI::showAsPoint()
{
	isBlock = false;
	endIsCut = false;
	besideRect = iconRect = {};
	itemLabel.setVisible(true);
}

Rectangle<int> TimeTriggerUI::layoutBlock(int x, int bodyWidth, int viewWidth, bool cut)
{
	isBlock = true;
	endIsCut = cut;
	triggerWidth = jmax(4, bodyWidth);   // one frame, seen from far away
	flagXOffset = 0;

	const int buttons = item->isSelected ? buttonsWidth : 0;
	nameInside = triggerWidth >= nameFitsFrom;
	buttonsInside = nameInside && triggerWidth >= iconWidth + textWidth + buttons + handleWidth;
	const int content = iconWidth + textWidth + (buttonsInside ? buttons : 0) + handleWidth;
	nameShift = nameInside ? jlimit(0, jmax(0, triggerWidth - content), -x) : 0;

	const int beside = (nameInside ? 0 : iconWidth + textWidth) + (buttonsInside ? 0 : buttons);
	const int right = x + triggerWidth + handleWidth;
	besideIsLeft = beside > 0 && right + beside > viewWidth && x - beside >= 0;
	startXOffset = besideIsLeft ? beside : 0;
	return Rectangle<int>(x - startXOffset, 0, beside + triggerWidth + handleWidth, 0);
}

void TimeTriggerUI::resizedBlock()
{
	const int y = (int)(item->flagY->floatValue() * (getHeight() - 20));
	flagRect = Rectangle<int>(startXOffset, y, triggerWidth, blockHeight);
	lineRect = flagRect.withWidth(jmin(6, triggerWidth));
	// The end of a short block is held just behind it, so that the block itself can be held too.
	const int into = jlimit(0, handleWidth - 2, triggerWidth - 10);
	lengthRect = Rectangle<int>(flagRect.getRight() - into, y, handleWidth, blockHeight);

	const int beside = getWidth() - triggerWidth - handleWidth;
	besideRect = beside <= 0 ? Rectangle<int>()
		: Rectangle<int>(besideIsLeft ? 0 : flagRect.getRight() + handleWidth, y, beside, blockHeight);

	Rectangle<int> inside = flagRect.withTrimmedLeft(nameShift).withTrimmedRight(handleWidth);
	Rectangle<int> outside = besideRect;
	Rectangle<int>& name = nameInside ? inside : outside;
	iconRect = name.removeFromLeft(iconWidth);
	itemLabel.setBounds(name.removeFromLeft(textWidth));

	if (!item->isSelected) return;
	Rectangle<int> p = (buttonsInside ? inside : outside).reduced(0, 2);
	if (enabledBT != nullptr) enabledBT->setBounds(p.removeFromLeft(16));
	if (lockUI != nullptr) lockUI->setBounds(p.removeFromLeft(16));
	p.removeFromLeft(2);
	if (itemColorUI != nullptr) itemColorUI->setBounds(p.removeFromLeft(16).reduced(1));
	p.removeFromLeft(2);
	if (removeBT != nullptr) removeBT->setBounds(p.removeFromLeft(16));
}

void TimeTriggerUI::drawIcon(Graphics& g, Rectangle<float> area, TimeTrigger::Does does)
{
	const auto r = area.withSizeKeepingCentre(9, 9);
	Path p;
	switch (does)
	{
	case TimeTrigger::Does::player:    // plays
		p.addTriangle(r.getTopLeft(), r.getBottomLeft(), { r.getRight(), r.getCentreY() });
		g.fillPath(p);
		break;
	case TimeTrigger::Does::value:     // a fader
		g.fillRect(r.getX(), r.getCentreY() - .75f, r.getWidth(), 1.5f);
		g.fillRect(r.getCentreX(), r.getY(), 3.f, r.getHeight());
		break;
	case TimeTrigger::Does::other:     // a flash
		p.addTriangle(r.getX() + 6, r.getY() - 1, r.getX() + 1, r.getCentreY() + 1, r.getCentreX() + 1, r.getCentreY() + 1);
		p.addTriangle(r.getX() + 3, r.getBottom() + 1, r.getRight() - 1, r.getCentreY() - 1, r.getCentreX() - 1, r.getCentreY() - 1);
		g.fillPath(p);
		break;
	case TimeTrigger::Does::nothing:   // an empty ring: it does nothing yet
		g.drawEllipse(r.reduced(1), 1.2f);
		break;
	}
}

void TimeTriggerUI::paintBlock(Graphics& g)
{
	const auto does = item->whatItDoes();
	Colour c = item->itemColor->getColor();
	if (!item->itemColor->isOverriden) c = does == TimeTrigger::Does::player ? Colour(0xff2b6a87) : c.brighter(.35f);   // nobody chose one
	const bool enabled = item->enabled->boolValue();
	if (!enabled) c = c.darker(.6f).withMultipliedAlpha(.7f);
	const auto body = flagRect.toFloat();

	// How far it reaches, over the whole layer, faintly: blocks that overlap stay apart.
	g.setColour(c.withMultipliedAlpha(.12f));
	g.fillRect(body.withY(0).withHeight((float)getHeight()));

	g.setColour(c);
	g.fillRoundedRectangle(body, 2.f);
	if (item->isUILocked->boolValue())
	{
		g.setTiledImageFill(ImageCache::getFromMemory(TimelineBinaryData::smallstripe_png, TimelineBinaryData::smallstripe_pngSize), 0, 0, .1f);
		g.fillRect(flagRect);
	}

	Colour edge = c.brighter(.5f);
	if (item->isSelected) edge = HIGHLIGHT_COLOR;
	else if (item->isPreselected) edge = PRESELECT_COLOR;
	else if (item->collisionState && enabled) edge = GREEN_COLOR.darker();
	g.setColour(edge);
	if (triggerWidth > 6) g.drawRoundedRectangle(body.reduced(.5f), 2.f, item->isSelected ? 1.5f : 1.f);
	else g.fillRect(body);

	if (endIsCut)
	{
		// It would go on: a torn edge in place of the handle.
		Path torn;
		const float x = body.getRight();
		torn.startNewSubPath(x, body.getY());
		for (int i = 1; i <= 4; ++i) torn.lineTo(x - (i % 2 == 1 ? 5.f : 0.f), body.getY() + i * body.getHeight() / 4);
		g.strokePath(torn, PathStrokeType(1.5f));
	}
	else if (triggerWidth >= 16)
	{
		g.fillRect(body.withLeft(body.getRight() - 3.f));   // the end is held here
	}

	// What stands beside the block may lie over another one.
	g.setColour(BG_COLOR.withAlpha(item->isSelected ? .9f : .6f));
	g.fillRoundedRectangle(besideRect.toFloat(), 2.f);

	g.setColour(TEXT_COLOR.withAlpha(enabled ? 1.f : .5f));
	drawIcon(g, iconRect.toFloat(), does);
}

void TimeTriggerUI::paint(Graphics & g)
{
	if (isBlock) { paintBlock(g); return; }

	Colour c = item->itemColor->getColor();
	if (!item->enabled->boolValue()) c = c.darker(.6f).withAlpha(.7f);
	if (triggerWidth > 0)
	{
		g.setColour(c.withAlpha(.4f));
		g.fillRect(startXOffset + 1, 0, triggerWidth - 1, getHeight());
	}

	g.setColour(c);
	
	g.fillRect(flagRect);


	if (item->isUILocked->boolValue())
	{
		g.setTiledImageFill(ImageCache::getFromMemory(TimelineBinaryData::smallstripe_png, TimelineBinaryData::smallstripe_pngSize), 0, 0, .1f); 
		g.fillRect(flagRect);
	}

	if (item->isSelected) c = HIGHLIGHT_COLOR;
	else if (item->isPreselected) c = PRESELECT_COLOR;
	else if (item->length->floatValue() > 0 ? item->collisionState : item->isTriggered->boolValue()) c = GREEN_COLOR.darker();
	g.setColour(c.brighter());
	g.drawRect(flagRect);
	g.drawVerticalLine(startXOffset, 0, (float)getHeight());
	if (triggerWidth > 0)
		g.drawVerticalLine(startXOffset + triggerWidth, 0, (float)getHeight());

}

void TimeTriggerUI::resized()
{
	if (isBlock) { resizedBlock(); return; }

	Rectangle<int> r = getLocalBounds();

	int ty = (int)(item->flagY->floatValue()*(getHeight() - 20));

	flagRect = r.translated(flagXOffset, ty).withSize(labelWidth, 20);
	lineRect = r.translated(startXOffset, 0).withWidth(6);
	lengthRect = r.translated(startXOffset + triggerWidth - 6, 0).withWidth(8);

	Rectangle<int> p = flagRect.reduced(2, 2);
	if (item->isSelected)
	{

		removeBT->setBounds(p.removeFromRight(p.getHeight()));
		p.removeFromRight(2);
		itemColorUI->setBounds(p.removeFromRight(p.getHeight()).reduced(1));
		enabledBT->setBounds(p.removeFromRight(15));
		p.removeFromRight(2);
		if(lockUI != nullptr) lockUI->setBounds(p.removeFromRight(p.getHeight()));
	}

	itemLabel.setBounds(p);
}

bool TimeTriggerUI::hitTest(int x, int y)
{
	if (flagRect.contains(x, y)) return true;
	if (lineRect.contains(x, y)) return true;
	if (lengthRect.contains(x, y)) return true;
	// The name beside a short block does not take the clicks meant for what lies behind it; the
	// buttons of a selected one work.
	if (isBlock && item->isSelected && besideRect.contains(x, y)) return true;
	return false;
}

void TimeTriggerUI::updateSizeFromName()
{
	textWidth = itemLabel.getFont().getStringWidth(itemLabel.getText()) + 12;
	int newWidth = textWidth + 3;
	if (item->isSelected)
	{
		newWidth += 60; //for all the buttons
	}
	labelWidth = newWidth;
	triggerUIListeners.call(&TimeTriggerUIListener::timeTriggerTimeChanged, this);
}

void TimeTriggerUI::mouseDown(const MouseEvent& e)
{
	BaseItemUI::mouseDown(e);

	flagYAtMouseDown = item->flagY->floatValue();

	if (item->isUILocked->boolValue()) return;

	item->setMovePositionReference(true);
	draggingLength = lengthRect.contains(e.getEventRelativeTo(this).getPosition());
	lengthAtMouseDown = item->length->floatValue();
	timeAtMouseDown = item->time->floatValue();

	triggerUIListeners.call(&TimeTriggerUIListener::timeTriggerMouseDown, this, e);
}

void TimeTriggerUI::mouseDrag(const MouseEvent & e)
{
	if (itemLabel.isBeingEdited()) return;

	BaseItemUI::mouseDrag(e);
	
	if (item->isUILocked->boolValue()) return; //After that, nothing will changed if item is locked
	
	if (e.mods.isLeftButtonDown())
	{
		setMouseCursor(MouseCursor::LeftRightResizeCursor);
		triggerUIListeners.call(&TimeTriggerUIListener::timeTriggerDragged, this, e);
	}

/*	if (!e.mods.isCommandDown() && item->selectionManager->currentInspectables.size() == 1)
	{
		float ty = flagYAtMouseDown + e.getOffsetFromDragStart().y * 1.f / (getHeight() - 20);
		item->flagY->setValue(ty);
	}
	*/
}

void TimeTriggerUI::mouseUp(const MouseEvent & e)
{
	BaseItemUI::mouseUp(e);

	if (item->isUILocked->boolValue()) return;
	bool moved = flagYAtMouseDown != item->flagY->floatValue() || timeAtMouseDown != item->time->floatValue();
	bool resized = lengthAtMouseDown != item->length->floatValue();
	if (!moved && !resized) return;

	Array<UndoableAction*> actions;
	if (resized) actions.add(item->length->setUndoableValue(lengthAtMouseDown, item->length->floatValue(), true));
	if (moved && item->selectionManager->currentInspectables.size() >= 2)
		item->addMoveToUndoManager(true);
	else if (moved)
	{
		if (flagYAtMouseDown != item->flagY->floatValue())
			actions.add(item->flagY->setUndoableValue(flagYAtMouseDown, item->flagY->floatValue(), true));
		if (timeAtMouseDown != item->time->floatValue())
			actions.add(item->time->setUndoableValue(timeAtMouseDown, item->time->floatValue(), true));
	}
	if (!actions.isEmpty()) UndoMaster::getInstance()->performActions("Move Trigger \"" + item->niceName + "\"", actions);
}

void TimeTriggerUI::mouseMove(const MouseEvent& e)
{
	if (item->isUILocked->boolValue()) setMouseCursor(MouseCursor::NormalCursor);
	else if (lengthRect.contains(e.getEventRelativeTo(this).getPosition())) setMouseCursor(MouseCursor::LeftRightResizeCursor);
	else setMouseCursor(MouseCursor::UpDownLeftRightResizeCursor);
}

void TimeTriggerUI::containerChildAddressChangedAsync(ControllableContainer * cc)
{
	BaseItemUI::containerChildAddressChangedAsync(cc);
	updateSizeFromName();
}

void TimeTriggerUI::controllableFeedbackUpdateInternal(Controllable * c)
{
	if (c == item->time || c == item->length)
	{
		triggerUIListeners.call(&TimeTriggerUIListener::timeTriggerTimeChanged, this);
	} else if (c == item->flagY)
	{
		repaint();
		resized();
	} else if (c == item->isTriggered)
	{
		repaint();
	} else if (c == item->isUILocked)
	{
		repaint();
	}
	else repaint(); // Duration feedback is optional and appears only for nonzero lengths.
}

void TimeTriggerUI::inspectableSelectionChanged(Inspectable * i)
{
	BaseItemUI::inspectableSelectionChanged(i);
	removeBT->setVisible(item->isSelected);
	enabledBT->setVisible(item->isSelected);
	if(lockUI != nullptr) lockUI->setVisible(item->isSelected);
	if(itemColorUI != nullptr) itemColorUI->setVisible(item->isSelected);

	updateSizeFromName();

	triggerUIListeners.call(&TimeTriggerUIListener::timeTriggerDeselected, this);
}
