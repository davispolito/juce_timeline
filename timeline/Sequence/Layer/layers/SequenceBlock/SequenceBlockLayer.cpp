/*
  ==============================================================================

	SequenceBlockLayer.cpp
	Created: 20 Nov 2016 3:08:41pm
	Author:  Ben Kuper

  ==============================================================================
*/
#include "JuceHeader.h"

SequenceBlockLayer::SequenceBlockLayer(Sequence* _sequence, var params) :
	SequenceLayer(_sequence, getTypeString()),
	blockManager(this, dynamic_cast<SequenceManager*>(Engine::mainEngine->getControllableContainerForAddress(params.getProperty("manager", "")))),
	currentBlock(nullptr)
{

	addChildControllableContainer(&blockManager);
	blockManager.addBaseManagerListener(this);
}

SequenceBlockLayer::~SequenceBlockLayer()
{
	clearItem();
}

void SequenceBlockLayer::getSnapTimes(Array<float>* arrayToFill)
{
	blockManager.getSnapTimes(arrayToFill);
}

void SequenceBlockLayer::clearItem()
{
	if (tickHeld != nullptr && !tickHeldRef.wasObjectDeleted()) tickHeld->setNestedPlayHolder(this, false);
	tickHeld = nullptr;
	tickHeldRef = nullptr;
	blockManager.clear();
	SequenceLayer::clearItem();
}

void SequenceBlockLayer::itemAdded(LayerBlock* item)
{
	publishTickList();
	sequence->tickGraphChanged();
	if (isCurrentlyLoadingData || Engine::mainEngine->isLoadingFile) return;
	updateCurrentBlock();
}

void SequenceBlockLayer::itemsAdded(Array<LayerBlock*> items)
{
	publishTickList();
	sequence->tickGraphChanged();
	if (isCurrentlyLoadingData || Engine::mainEngine->isLoadingFile) return;
	updateCurrentBlock();
}

void SequenceBlockLayer::itemRemoved(LayerBlock* item)
{
	publishTickList();
	sequence->tickGraphChanged();
	updateCurrentBlock();
}
void SequenceBlockLayer::itemsRemoved(Array<LayerBlock*> items)
{
	publishTickList();
	sequence->tickGraphChanged();
	updateCurrentBlock();
}

//==============================================================================
// Tick-driven sequences. See SequenceBlockLayer.h and SequenceTickDriver.h.

void SequenceBlockLayer::buildTickList()
{
	if (!sequence->isTickDriven() || isClearing || sequence->isClearing) { tickList.reset(); return; }

	auto list = std::make_shared<SequenceTickBlockList>();
	list->enabled = enabled->boolValue() && sequence->enabled->boolValue();
	list->entries.reserve(static_cast<std::size_t>(blockManager.items.size()));
	for (auto* item : blockManager.items)
	{
		auto* block = dynamic_cast<SequenceBlock*>(item);
		if (block == nullptr) continue;
		SequenceTickBlockList::Entry entry;
		entry.id = block->tickId;
		entry.start = block->time->floatValue();
		entry.coreLength = block->coreLength->floatValue();
		entry.end = block->getEndTime();
		entry.offset = block->sequenceStartOffset->floatValue();
		entry.enabled = block->enabled->boolValue();
		if (Sequence* child = block->getTargetSequence())
			if (child != sequence && !child->isClearing) entry.child = child->tickNode;
		list->entries.push_back(std::move(entry));
	}
	tickList = std::move(list);
}

void SequenceBlockLayer::publishTickList()
{
	if (!sequence->isTickDriven())
	{
		tickList.reset();
		return;
	}
	if (isClearing || sequence->isClearing) return;
	buildTickList();
	sequence->publishTickContent();
}

double SequenceBlockLayer::getTickNestedTime(SequenceBlock* block, Sequence* child, double parentTime)
{
	double relative = jmax(0.0, parentTime - block->time->floatValue());
	const double core = block->coreLength->floatValue();
	if (core > 0) relative = std::fmod(relative, core);
	double t = block->sequenceStartOffset->floatValue() + relative * child->playSpeed->doubleValue();
	const double total = child->totalTime->doubleValue();
	if (child->loopParam->boolValue() && total > 0)
	{
		t = std::fmod(t, total);
		if (t < 0) t += total;
	}
	return jlimit(0.0, total, t);
}

void SequenceBlockLayer::updateTickHold()
{
	Sequence* wanted = nullptr;
	if (!isClearing && sequence->isTickDriven() && enabled->boolValue() && sequence->enabled->boolValue()
		&& sequence->isPlaying->boolValue())
	{
		ScopedLock lock(blockLock);
		if (currentBlock != nullptr && !currentBlockRef.wasObjectDeleted()
			&& !currentBlock->tickRefusedCycle && !currentBlock->tickRefusedSecondParent)
		{
			Sequence* child = currentBlock->getTargetSequence();
			if (child != nullptr && child != sequence && child->isTickDriven() && !child->isClearing) wanted = child;
		}
	}

	Sequence* held = tickHeldRef.wasObjectDeleted() ? nullptr : tickHeld;
	if (held == wanted) return;
	tickHeld = wanted;
	tickHeldRef = wanted;
	if (held != nullptr) held->setNestedPlayHolder(this, false);
	if (wanted != nullptr) wanted->setNestedPlayHolder(this, true);
}

void SequenceBlockLayer::updateCurrentBlock()
{
	if (isClearing) return;
	if (!enabled->boolValue() || !sequence->enabled->boolValue()) return;

	SequenceBlock* b = (SequenceBlock*)blockManager.getBlockAtTime(sequence->currentTime->floatValue(), false, false);

	ScopedLock lock(blockLock);

	const bool tickNested = sequence->isTickDriven();

	if (b == currentBlock)
	{
		if (tickNested) updateTickHold();
		return;
	}

	if (!currentBlockRef.wasObjectDeleted() && currentBlock != nullptr)
	{
		currentBlock->isActive->setValue(false);
		if (tickNested) currentBlock->setTickRefused(currentBlock->tickRefusedCycle, false);   // asked anew when it is active again
		else if (Sequence* s = currentBlock->getTargetSequence()) s->pauseTrigger->trigger();
	}

	if (b != nullptr)
	{
		if (Sequence* s = b->getTargetSequence())
		{
			if (s == sequence)
			{
				LOGWARNING("Cannot control the sequence from within itself, this is how you create black holes !");
				if (tickNested) updateTickHold();
				return;
			}
		}
	}


	currentBlock = b;
	currentBlockRef = b;

	if (!currentBlockRef.wasObjectDeleted() && currentBlock != nullptr)
	{

		currentBlock->isActive->setValue(true);

		updateCurrentSequenceTime();
		if (!tickNested && sequence->isPlaying->boolValue())
		{
			if (Sequence* s = currentBlock->getTargetSequence()) s->playTrigger->trigger();
		}
	}

	if (tickNested) updateTickHold();
}
void SequenceBlockLayer::updateCurrentSequenceTime()
{
	if (isClearing) return;
	if (!enabled->boolValue() || !sequence->enabled->boolValue()) return;
	
	ScopedLock lock(blockLock);

	if (currentBlock == nullptr) return;

	if (sequence->isTickDriven())
	{
		// While the parent plays, the tick sets the nested sequence's time. While it stands
		// still (someone moves its playhead), the nested sequence follows from here, unless
		// it is playing by itself or for another block.
		if (sequence->isPlaying->boolValue()) return;
		Sequence* s = currentBlock->getTargetSequence();
		if (s == nullptr || s == sequence || !s->isTickDriven() || s->isPlaying->boolValue() || !s->nestedPlayHolders.isEmpty()) return;
		if (currentBlock->tickRefusedCycle) return;
		s->setCurrentTime(getTickNestedTime(currentBlock, s, sequence->currentTime->floatValue()), true, true);
		return;
	}

	if (Sequence* s = currentBlock->getTargetSequence())
	{
		float t = currentBlock->getRelativeTime(sequence->currentTime->floatValue(), true) + currentBlock->sequenceStartOffset->floatValue();

		if (sequence->isPlaying->boolValue())
		{
			if (sequence->isSeeking || t < s->currentTime->floatValue() || !s->isPlaying->boolValue())
			{
				s->setCurrentTime(t, true, true);
				s->playTrigger->trigger();
			}
		}
		else
		{
			s->setCurrentTime(t, true, true);
		}
	}
}

void SequenceBlockLayer::onContainerParameterChangedInternal(Parameter* p)
{
	SequenceLayer::onContainerParameterChangedInternal(p);

	if (p == enabled)
	{
		publishTickList();
		if (sequence->isTickDriven())
		{
			if (enabled->boolValue())
			{
				updateCurrentBlock();
				updateCurrentSequenceTime();
			}
			updateTickHold();
		}
		else if (!enabled->boolValue())
		{
			ScopedLock lock(blockLock);
			if (!currentBlockRef.wasObjectDeleted() && currentBlock != nullptr)
			{
				if (Sequence* s = currentBlock->getTargetSequence()) s->pauseTrigger->trigger();
			}
		}
		else
		{
			updateCurrentBlock();
			updateCurrentSequenceTime();
		}

	}
}

void SequenceBlockLayer::onControllableFeedbackUpdateInternal(ControllableContainer* cc, Controllable* c)
{
	SequenceLayer::onControllableFeedbackUpdateInternal(cc, c);

	// cc is the block manager; the block is the parameter's own container.
	if (auto* block = c != nullptr ? dynamic_cast<SequenceBlock*>(c->parentContainer.get()) : nullptr)
	{
		if (c == block->time || c == block->coreLength || c == block->loopLength || c == block->enabled
			|| c == block->sequenceStartOffset || c == block->target)
		{
			publishTickList();
			if (c == block->target) sequence->tickGraphChanged();
		}
	}

	if (!currentBlockRef.wasObjectDeleted() && currentBlock != nullptr)
	{
		if (c == currentBlock->enabled || c == currentBlock->coreLength || c == currentBlock->loopLength)
		{
			updateCurrentBlock();
			updateCurrentSequenceTime();
		}
		else if (c == currentBlock->time) updateCurrentSequenceTime();

	}
}

void SequenceBlockLayer::selectAll(bool addToSelection)
{
	blockManager.askForSelectAllItems(addToSelection);
	setSelected(false);
}

var SequenceBlockLayer::getJSONData(bool includeNonOverriden)
{
	var data = SequenceLayer::getJSONData(includeNonOverriden);
	data.getDynamicObject()->setProperty(blockManager.shortName, blockManager.getJSONData());

	return data;
}

void SequenceBlockLayer::loadJSONDataInternal(var data)
{
	SequenceLayer::loadJSONDataInternal(data);
	blockManager.loadJSONData(data.getProperty(blockManager.shortName, var()));
}

SequenceLayerPanel* SequenceBlockLayer::getPanel()
{
	return new SequenceBlockLayerPanel(this);
}

SequenceLayerTimeline* SequenceBlockLayer::getTimelineUI()
{
	return new SequenceBlockLayerTimeline(this);
}

void SequenceBlockLayer::sequenceCurrentTimeChanged(Sequence*, float, bool)
{
	updateCurrentBlock();
	updateCurrentSequenceTime();
}

void SequenceBlockLayer::sequencePlayStateChanged(Sequence*)
{
	if (isClearing) return;
	if (!enabled->boolValue() || !sequence->enabled->boolValue()) return;

	if (sequence->isTickDriven())
	{
		// The tick holds the nested sequence at the parent's time; here only isPlaying follows.
		updateCurrentBlock();
		updateTickHold();
		return;
	}

	if (!sequence->isPlaying->boolValue())
	{
		ScopedLock lock(blockLock);

		if (currentBlock != nullptr)
		{
			if (Sequence* s = currentBlock->getTargetSequence()) s->pauseTrigger->trigger();
		}
	}
	else
	{
		ScopedLock lock(blockLock);

		if (currentBlock != nullptr && enabled->boolValue())
		{
			if (Sequence* s = currentBlock->getTargetSequence())
			{
				updateCurrentSequenceTime();
				s->playTrigger->trigger();
			}
		}
	}
}