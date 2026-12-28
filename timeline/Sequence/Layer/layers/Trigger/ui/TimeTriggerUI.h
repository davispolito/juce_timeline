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
	double pixelsPerSecond = 0;

	// The fades of a block: drawn on its body, dragged by a handle where each is full (cmixer).
	static constexpr int fadesFrom = 36;   // pixels: a shorter body has no handles
	TriggerFadeHandle fadeInHandle, fadeOutHandle;
	void updateFadeHandles();

	/** The manager this trigger is in, which is also the host of what it holds beyond its actions (TimeTriggerManager's hooks). */
	TimeTriggerManager* getHost() const;
	/** What getBlockBodySignature said when the body was last drawn (TimeTriggerManagerUI polls it). */
	std::uint64_t bodySignature = 0;
	/** Where a level is drawn. */
	float yForLevel(double level) const;
	void paintFades(Graphics& g);
	String fadeText(bool incoming) const;

	enum FadeMenu { fadeInShapes = 1, fadeOutShapes = 11, noFades = 20 };   // plus TriggerFades::Shape
	void addFadeItems(PopupMenu& menu, bool incoming) const;
	void showFadeMenu(bool withIn, bool withOut);
	void fadeMenuResult(int result);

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
	void mouseEnter(const MouseEvent &e) override;
	void mouseExit(const MouseEvent &e) override;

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
		/** One of its fades is being dragged; null: no longer. */
		virtual void timeTriggerFadeDragged(TimeTriggerUI*, TriggerFadeHandle*) {}
	};

	ListenerList<TimeTriggerUIListener> triggerUIListeners;
	void addTriggerUIListener(TimeTriggerUIListener* newListener) { triggerUIListeners.add(newListener); }
	void removeTriggerUIListener(TimeTriggerUIListener* listener) { triggerUIListeners.remove(listener); }

private:
	// While a fade is dragged. The frames are those drawn when it began.
	bool fadeMoved = false;
	int fadeInAtMouseDown = 0, fadeOutAtMouseDown = 0;
	double fadeInBefore = 0, fadeOutBefore = 0, pixelsPerFrameAtMouseDown = 0;
	void fadeMouseDown();
	void fadeMouseDrag(bool incoming, int pixels);
	void fadeMouseUp();
};
