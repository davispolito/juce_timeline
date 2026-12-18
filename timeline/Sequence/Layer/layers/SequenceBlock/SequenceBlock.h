/*
  ==============================================================================

    SequenceBlock.h
    Created: 8 Feb 2017 12:20:02pm
    Author:  Ben

  ==============================================================================
*/

#pragma once

class SequenceManager;

class SequenceBlock :
	public LayerBlock
{
public:
	SequenceBlock(SequenceManager * manager);
	virtual ~SequenceBlock();

	TargetParameter * target;
	FloatParameter* sequenceStartOffset;

	Sequence* targetSequence;
	WeakReference<Inspectable> sequenceRef;

	void setTargetSequence(Sequence* sequence);
	Sequence* getTargetSequence();

	// Tick-driven sequences (cmixer, send tick step 2).

	/** Names this block in what the tick hands to the message thread. Never reused. */
	const std::uint64_t tickId;
	static SequenceBlock* findByTickId(std::uint64_t id);

	/** Message thread. The tick does not play this block's sequence: following it would lead
		back to the sequence the block is in (a cycle), or another block is playing the same
		sequence at this moment. Shown as a warning on the block and logged. */
	bool tickRefusedCycle = false, tickRefusedSecondParent = false;
	void setTickRefused(bool cycle, bool secondParent);


	void onContainerParameterChangedInternal(Parameter *) override;
	DECLARE_TYPE("SequenceBlock");
};


