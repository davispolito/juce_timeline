/*
  ==============================================================================

    TimeTriggerUI.h
    Created: 10 Dec 2016 11:57:16am
    Author:  Ben

  ==============================================================================
*/

#pragma once

class TimeTriggerUI :
	public BaseItemUI<TimeTrigger>
{
public:
	TimeTriggerUI(TimeTrigger * tt);
	~TimeTriggerUI();
	
	//layout
	Rectangle<int> flagRect;
	Rectangle<int> lineRect;
	Rectangle<int> lengthRect;

	std::unique_ptr<BoolToggleUI> lockUI;

	static constexpr int blockHeight = 20;
	static constexpr int iconWidth = 16;
	static constexpr int buttonsWidth = 72;
	static constexpr int handleWidth = 8;
	static constexpr int nameFitsFrom = 56;

	//interaction
	float timeAtMouseDown;
	float lengthAtMouseDown;
	float flagYAtMouseDown;
	bool draggingLength = false;

	int startXOffset;
	int flagXOffset; //to avoid end of layer overflow
	int labelWidth;
	int triggerWidth;

	// A trigger with a length is a block (cmixer): its body runs from start to end. The name, the icon
	// and, when it is selected, the buttons go into the body if they fit, beside it if not.
	bool isBlock = false;
	bool endIsCut = false;      // the length passes the end of the sequence
	Rectangle<int> iconRect;
	Rectangle<int> besideRect;  // what stands beside the body
	/** The bounds of a block that begins at x, in a view that is viewWidth wide. */
	Rectangle<int> layoutBlock(int x, int bodyWidth, int viewWidth, bool cut);
	void showAsPoint();

	void paint(Graphics &g) override;
	void resized() override;

	bool hitTest(int x, int y) override;

	void updateSizeFromName();
	int textWidth = 0;
	int nameShift = 0;          // the name stays in view while its block begins left of it
	bool nameInside = false, buttonsInside = false, besideIsLeft = false;
	void paintBlock(Graphics& g);
	void resizedBlock();
	static void drawIcon(Graphics& g, Rectangle<float> area, TimeTrigger::Does does);

	void mouseDown(const MouseEvent &e) override;
	void mouseDrag(const MouseEvent &e) override;
	void mouseUp(const MouseEvent &e) override;
	void mouseMove(const MouseEvent &e) override;

	void containerChildAddressChangedAsync(ControllableContainer *) override;
	void controllableFeedbackUpdateInternal(Controllable *) override;
	void inspectableSelectionChanged(Inspectable *) override;
	
	class TimeTriggerUIListener
	{
	public:
		virtual ~TimeTriggerUIListener() {}
		virtual void timeTriggerTimeChanged(TimeTriggerUI *) {}
		virtual void timeTriggerMouseDown(TimeTriggerUI*, const MouseEvent&) {}
		virtual void timeTriggerDragged(TimeTriggerUI*, const MouseEvent&) {}
		virtual void timeTriggerDeselected(TimeTriggerUI *) {}
	};

	ListenerList<TimeTriggerUIListener> triggerUIListeners;
	void addTriggerUIListener(TimeTriggerUIListener* newListener) { triggerUIListeners.add(newListener); }
	void removeTriggerUIListener(TimeTriggerUIListener* listener) { triggerUIListeners.remove(listener); }

};
