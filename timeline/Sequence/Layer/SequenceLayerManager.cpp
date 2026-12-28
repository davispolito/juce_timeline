/*
  ==============================================================================

	SequenceLayerManager.cpp
	Created: 28 Oct 2016 8:15:28pm
	Author:  bkupe

  ==============================================================================
*/

#include "JuceHeader.h"
#include "layers/video/VideoFileHelpers.h"

SequenceLayerManager::SequenceLayerManager(Sequence* _sequence) :
	BaseManager<SequenceLayer>("Layers"),
	sequence(_sequence)
{
	itemDataType = "SequenceLayer";
	hideInEditor = true;
	managerFactory = &factory;

	hideInRemoteControl = true;
	defaultHideInRemoteControl = true;
}

SequenceLayerManager::~SequenceLayerManager()
{
	rowsUpdater.cancelPendingUpdate();
}

void SequenceLayerManager::fileDropped(String file)
{
	const String lower = file.toLowerCase();
	if (lower.endsWith("mp3") || lower.endsWith("wav") || lower.endsWith("aiff")) createAudioLayerForFile(file);

	if (VideoFileHelpers::isVideoOrImageFile(file)) createVideoLayerForFile(file);
}

SequenceLayer* SequenceLayerManager::createItem()
{
	return new SequenceLayer(sequence);
}

void SequenceLayerManager::tickLayersChanged(const Array<SequenceLayer*>& added)
{
	if (sequence == nullptr || sequence->isClearing) return;
	if (sequence->isTickDriven())
	{
		for (auto* layer : added) layer->buildTickList();
		sequence->publishTickContent();
	}
	sequence->tickGraphChanged();
}

void SequenceLayerManager::addItemInternal(SequenceLayer* layer, var) { tickLayersChanged({ layer }); rowsChanged(); }
void SequenceLayerManager::addItemsInternal(Array<SequenceLayer*> layers, var) { tickLayersChanged(layers); rowsChanged(); }
void SequenceLayerManager::removeItemInternal(SequenceLayer*) { tickLayersChanged({}); rowsChanged(); }
void SequenceLayerManager::removeItemsInternal(Array<SequenceLayer*>) { tickLayersChanged({}); rowsChanged(); }

void SequenceLayerManager::rowsChanged()
{
	if (sequence == nullptr || sequence->isClearing || isClearing || isCurrentlyLoadingData) return;
	// Not at once: this is told from the middle of a change of a parameter, and the lists lay their rows out on the next turn.
	rowsUpdater.triggerAsyncUpdate();
}

void SequenceLayerManager::RowsUpdater::handleAsyncUpdate()
{
	if (manager.sequence == nullptr || manager.sequence->isClearing || manager.isClearing) return;
	manager.managerNotifier.addMessage(new ManagerEvent(ManagerEvent::NEEDS_UI_UPDATE));
}

void SequenceLayerManager::setItemIndex(SequenceLayer* layer, int newIndex, bool addToUndo)
{
	if (getMoveRowActions != nullptr && layer != nullptr && addToUndo && !UndoMaster::getInstance()->isPerforming
		&& Engine::mainEngine != nullptr && !Engine::mainEngine->isLoadingFile)
	{
		// The host says what a move of this row means for the rows that go with it. An undoable move is one step.
		const Array<UndoableAction*> actions = getMoveRowActions(layer, newIndex);
		if (!actions.isEmpty()) UndoMaster::getInstance()->performActions("Move " + layer->niceName, actions);
		return;
	}

	BaseManager<SequenceLayer>::setItemIndex(layer, newIndex, addToUndo);
}

void SequenceLayerManager::createAudioLayerForFile(File f)
{
	for (auto& d : factory.defs)
	{
		if (((LayerDefinition*)d)->isAudio)
		{
			AudioLayer* layer = (AudioLayer*)factory.create(d);
			AudioLayerClip* clip = new AudioLayerClip();
			layer->clipManager.addItem(clip, false, false);
			addItem(layer, true, true);
			clip->filePath->setValue(f.getFullPathName());
			return;
		}
	}
}

void SequenceLayerManager::createVideoLayerForFile(File f)
{
#if JUCE_WINDOWS
	for (auto& d : factory.defs)
	{
		if (((LayerDefinition*)d)->isVideo)
		{
			VideoLayer* layer = (VideoLayer*)factory.create(d);
			VideoLayerClip* clip = layer->createVideoClip();
			clip->filePath->setValue(f.getFullPathName());
			layer->clipManager.addItem(clip, false, false);
			addItem(layer, true, true);
			return;
		}
	}
#endif
}

#if TIMELINE_UNIQUE_LAYER_FACTORY
SequenceLayer* SequenceLayerManager::addItemFromData(var data, bool addToUndo)
{
	String layerType = data.getProperty("type", "none");
	if (layerType.isEmpty()) return nullptr;
	SequenceLayer* i = SequenceLayerFactory::getInstance()->createSequenceLayer(sequence, layerType);
	if (i != nullptr) return addItem(i, data, fromUndoableAction);
	return nullptr;
}
Array<SequenceLayer*> SequenceLayerManager::addItemsFromData(var data, bool addToUndo)
{
	Array<SequenceLayer*> itemsToAdd;
	for (int i = 0; i < data.size(); i++)
	{
		String layerType = data.getProperty("type", "none");
		if (layerType.isEmpty()) continue;
		SequenceLayer* i = SequenceLayerFactory::getInstance()->createSequenceLayer(sequence, layerType);
		if (i != nullptr) itemsToAdd.add(i);
	}

	return addItems(itemsToAdd, data, addToUndo);
}
#endif
