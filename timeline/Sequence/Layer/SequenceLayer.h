/*
  ==============================================================================

    SequenceLayer.h
    Created: 28 Oct 2016 8:15:05pm
    Author:  bkupe

  ==============================================================================
*/

#pragma once

class SequenceLayerPanel;
class SequenceLayerTimeline;

class SequenceLayer :
	public BaseItem,
	public Sequence::SequenceListener
{
public:
	SequenceLayer(Sequence * _sequence = nullptr, const String &name = "New Layer");
	virtual ~SequenceLayer();

	Sequence * sequence;

	//UI
	IntParameter * uiHeight;

	virtual void addDefaultContent() {}

	/** How a host draws this row in the two lists of the editor (cmixer, tasks/0072). The plain layer is one row of its own colour
		that is always shown. A host that groups rows answers here: a row that is folded away is not placed in either list, and a row
		takes the colour of its group. Message thread. */
	virtual bool isRowHidden() const { return false; }
	virtual Colour getRowColor() const;

	/** Tell both lists that the rows were grouped, folded or coloured anew: they lay out again. */
	void rowLayoutChanged();

	Array<Inspectable *> selectAllItemsBetween(float start, float end);
	virtual Array<Inspectable*> selectAllItemsBetweenInternal(float start, float end);
	Array<UndoableAction*> getRemoveAllItemsBetween(float start, float end);
	virtual Array<UndoableAction*> getRemoveAllItemsBetweenInternal(float start, float end);
	Array<UndoableAction*> getInsertTimespan(float start, float length);
	virtual Array<UndoableAction*> getInsertTimespanInternal(float start, float length);
	Array<UndoableAction*> getRemoveTimespan(float start, float end);
	virtual Array<UndoableAction*> getRemoveTimespanInternal(float start, float end);

	virtual void getSnapTimes(Array<float> * arrayToFill) {}

	/** Tick-driven sequences: a layer the tick reads (triggers, sequence blocks) builds its
		published list anew. Sequence::republishTickLists calls it and then publishes. */
	virtual void buildTickList() {}
	/** The Sequence's fps or speed changed, and with it the times its frames are at. */
	virtual void frameGridChanged() {}

	//Factory
	virtual String getTypeString() const override { jassert(false); return ""; } //should be overriden

	//UI
	virtual SequenceLayerPanel * getPanel();
	virtual SequenceLayerTimeline * getTimelineUI();

	//InspectableEditor * getEditorInternal(bool isRoot, Array<Inspectable*> inspectables = {}) override;

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequenceLayer)
};