/*
  ==============================================================================

	AudioLayerClip.cpp
	Created: 8 Feb 2017 12:20:02pm
	Author:  Ben

  ==============================================================================
*/


namespace
{
	struct TickBlockRegistry
	{
		CriticalSection lock;
		std::map<std::uint64_t, SequenceBlock*> blocks;
	};

	TickBlockRegistry& tickBlockRegistry()
	{
		static TickBlockRegistry registry;
		return registry;
	}
}

SequenceBlock* SequenceBlock::findByTickId(std::uint64_t id)
{
	auto& registry = tickBlockRegistry();
	const ScopedLock lock(registry.lock);
	const auto it = registry.blocks.find(id);
	return it != registry.blocks.end() ? it->second : nullptr;
}

void SequenceBlock::setTickRefused(bool cycle, bool secondParent)
{
	if (cycle == tickRefusedCycle && secondParent == tickRefusedSecondParent) return;
	tickRefusedCycle = cycle;
	tickRefusedSecondParent = secondParent;

	static const String warningId("tickNested");
	if (cycle)
		setWarningMessage("This block is not played: its sequence leads back to the sequence this block is in.", warningId);
	else if (secondParent)
		setWarningMessage("This block is not played while another block is playing the same sequence.", warningId);
	else clearWarning(warningId);
}

SequenceBlock::SequenceBlock(SequenceManager* manager) :
	LayerBlock(getTypeString()),
	targetSequence(nullptr),
	tickId(nextSequenceTickId())
{
	jassert(manager != nullptr);

	{
		auto& registry = tickBlockRegistry();
		const ScopedLock lock(registry.lock);
		registry.blocks[tickId] = this;
	}
	showWarningInUI = true;

	target = addTargetParameter("Sequence", "The target Sequence to control", manager);
	target->targetType = TargetParameter::CONTAINER;
	target->maxDefaultSearchLevel = 0;

	sequenceStartOffset = addFloatParameter("Sequence Start Offset", "Offset at which the sequence will start", 0, 0);
	sequenceStartOffset->defaultUI = FloatParameter::TIME;
}

SequenceBlock::~SequenceBlock()
{
	{
		auto& registry = tickBlockRegistry();
		const ScopedLock lock(registry.lock);
		registry.blocks.erase(tickId);
	}
	setTargetSequence(nullptr);

}

void SequenceBlock::setTargetSequence(Sequence* sequence)
{
	if (sequence == targetSequence) return;


	targetSequence = sequence;
	sequenceRef = sequence;

	if (targetSequence != nullptr)
	{
		if (!isCurrentlyLoadingData && !coreLength->isOverriden) setCoreLength(targetSequence->totalTime->floatValue(), false);
	}
}

Sequence* SequenceBlock::getTargetSequence()
{
	return !sequenceRef.wasObjectDeleted() ? targetSequence : nullptr;
}

void SequenceBlock::onContainerParameterChangedInternal(Parameter* p)
{
	if (p == target) setTargetSequence(((Sequence*)target->targetContainer.get()));
}
