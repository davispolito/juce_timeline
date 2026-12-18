/*
  ==============================================================================

    SequenceBlockLayer.h
    Created: 20 Nov 2016 3:08:41pm
    Author:  Ben Kuper

  ==============================================================================
*/

#pragma once

class SequenceBlockLayer :
	public SequenceLayer,
	public SequenceBlockManager::ManagerListener
{
public:
	SequenceBlockLayer(Sequence* sequence, var params);
	~SequenceBlockLayer();
	
	SequenceBlockManager blockManager;

	SequenceBlock* currentBlock;
	CriticalSection blockLock;

	WeakReference<Inspectable> currentBlockRef;
	
	virtual void getSnapTimes(Array<float>* arrayToFill) override;

	virtual void clearItem() override;


	void itemAdded(LayerBlock* item) override;
	void itemsAdded(Array<LayerBlock*> items) override;
	void itemRemoved(LayerBlock* item) override;
	void itemsRemoved(Array<LayerBlock*> items) override;

	void updateCurrentBlock();

	void updateCurrentSequenceTime();

	// Tick-driven sequences (cmixer, send tick step 2). While this layer's Sequence is
	// tick-driven, SequenceTickDriver sets the time of the sequence a block plays, on the tick,
	// from the list published here: this layer then neither seeks that sequence nor starts
	// its clock while the parent plays. It still shows which block is active, and makes
	// isPlaying of the nested sequence follow.

	/** The blocks as last built; Sequence::publishTickContent gathers the layers' lists. */
	std::shared_ptr<const SequenceTickBlockList> tickList;
	void buildTickList() override;
	void publishTickList();

	/** Message thread. The nested sequence this layer makes play at the moment, if any. */
	WeakReference<Inspectable> tickHeldRef;
	Sequence* tickHeld = nullptr;
	void updateTickHold();

	/** child time = block offset + (parent time - block start) x child speed, limited to the
		child, or wrapped if the child loops. For the parent standing still (the tick does the
		same sum while it plays). */
	static double getTickNestedTime(SequenceBlock* block, Sequence* child, double parentTime);

	void onContainerParameterChangedInternal(Parameter* p) override;
	void onControllableFeedbackUpdateInternal(ControllableContainer *cc, Controllable * c) override;

	void selectAll(bool addToSelection = false) override;

	virtual var getJSONData(bool includeNonOverriden = false) override;
	virtual void loadJSONDataInternal(var data) override;

	virtual SequenceLayerPanel * getPanel() override;
	virtual SequenceLayerTimeline * getTimelineUI() override;
	
	void sequenceCurrentTimeChanged(Sequence *, float prevTime, bool evaluatedSkippedData) override;
	void sequencePlayStateChanged(Sequence *) override;
	//void sequencePlaySpeedChanged(Sequence*) override;


	static SequenceBlockLayer* create(Sequence* sequence, var params) { return new SequenceBlockLayer(sequence, params); }
	DECLARE_TYPE("Sequences");

	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequenceBlockLayer)
	
};