/*
  ==============================================================================

	TriggerFadeUI.cpp

  ==============================================================================
*/

TriggerFadeHandle::TriggerFadeHandle()
{
	setMouseCursor(MouseCursor::LeftRightResizeCursor);
	setRepaintsOnMouseActivity(true);
	setSize(size, size);
}

void TriggerFadeHandle::paint(Graphics& g)
{
	const auto r = getLocalBounds().toFloat().reduced(1.f);
	g.setColour(isMouseOverOrDragging() ? YELLOW_COLOR : Colours::black.withAlpha(.8f));
	g.fillEllipse(r);
	g.setColour(YELLOW_COLOR);
	g.drawEllipse(r, 1.5f);
}

TriggerFadeCurveEditor::TriggerFadeCurveEditor(TriggerFades& f, bool incoming) :
	fades(&f),
	curve((incoming ? f.inCurve : f.outCurve).get()),
	title(incoming ? "Fade in: level over the fade" : "Fade out: level over the fade")
{
	fades->listeners.add(this);
	curveUI.reset(new AutomationUI(curve));
	curveUI->keysUI.bgColor = BG_COLOR;
	curveUI->keysUI.transparentBG = false;
	addAndMakeVisible(curveUI.get());
	setSize(340, 200);
	curveUI->setViewRange(-.03f, 1.03f);   // the first and last key whole
}

TriggerFadeCurveEditor::~TriggerFadeCurveEditor()
{
	if (fades != nullptr) fades->listeners.remove(this);
}

void TriggerFadeCurveEditor::open(TriggerFades& fades, bool incoming, Component& beside, Rectangle<int> area)
{
	if ((incoming ? fades.inCurve : fades.outCurve) == nullptr) return;
	// Inside the window's content: that is where the shortcuts (undo) are listened to.
	auto* parent = beside.getTopLevelComponent();
	if (auto* window = dynamic_cast<ResizableWindow*>(parent)) if (auto* content = window->getContentComponent()) parent = content;
	CallOutBox::launchAsynchronously(std::make_unique<TriggerFadeCurveEditor>(fades, incoming), parent->getLocalArea(&beside, area), parent);
}

void TriggerFadeCurveEditor::paint(Graphics& g)
{
	g.setColour(TEXT_COLOR);
	g.setFont(12.f);
	g.drawText(title, getLocalBounds().removeFromTop(18).reduced(4, 0), Justification::centredLeft);
}

void TriggerFadeCurveEditor::resized()
{
	if (curveUI != nullptr) curveUI->setBounds(getLocalBounds().withTrimmedTop(18));
}

void TriggerFadeCurveEditor::fadeCurveGoes(Automation* c)
{
	if (c != curve) return;
	curveUI.reset();   // now: it draws from the curve
	fades->listeners.remove(this);
	fades = nullptr;
	curve = nullptr;
	if (auto* box = findParentComponentOfClass<CallOutBox>()) box->dismiss();
}
