/*
  ==============================================================================

    SequenceLayerManager.h
    Created: 28 Oct 2016 8:15:28pm
    Author:  bkupe

  ==============================================================================
*/
#pragma once

class SequenceLayerManager :
	public BaseManager<SequenceLayer>
{
public:
	SequenceLayerManager(Sequence * _sequence);
	~SequenceLayerManager();

	Sequence * sequence;
	Factory<SequenceLayer> factory;
	
	virtual void fileDropped(String file);

	class LayerDefinition : 
		public FactoryParametricDefinition<SequenceLayer, std::function<SequenceLayer *(Sequence *, var)>>
	{
	public:
		LayerDefinition(StringRef menu, StringRef type, std::function<SequenceLayer *(Sequence*, var)> func, Sequence* s, bool isAudio = false, bool isVideo = false) :
			FactoryParametricDefinition(menu, type, func),
			sequence(s),
			isAudio(isAudio),
			isVideo(isVideo)
		{
		}

		static LayerDefinition* createDef(StringRef menu, StringRef type, std::function<SequenceLayer* (Sequence*, var)> func, Sequence* s, bool isAudio = false, bool isVideo = false)
		{
			return new LayerDefinition(menu, type, func, s, isAudio, isVideo);
		}

		virtual ~LayerDefinition() {}

		Sequence* sequence;
		bool isAudio;
		bool isVideo;

		SequenceLayer* create() override { return createFunc(sequence, params); }

		template<class S>
		static LayerDefinition* createDef(StringRef menu, StringRef type, Sequence* s, var params = new DynamicObject())
		{
			return createDef(menu, type, &LayerDefinition::createTemplated<S>, params);
		}

		template<class S>
		static SequenceLayer * createTemplated(Sequence * s, var params = new DynamicObject()) { return new S(s, params); }

	};


	SequenceLayer * createItem() override;

	/** Hooks for a host that keeps some rows together (cmixer, tasks/0072). All of them are for the message thread; with none set the
		manager is the plain one.

		getMoveRowActions: the undoable actions that move `layer` so that it ends at `newIndex` of the flat list (as setItemIndex says),
		for a group that moves as one or a row that must stay in its group. An empty array: nothing moves (refused, or already there).
		getAddEntries: what the + of the editor offers besides the layer types: a name, the sub-menu it is listed under, and what it does. */
	struct AddEntry
	{
		String subMenu;
		String name;
		std::function<void()> create;
	};

	std::function<Array<UndoableAction*>(SequenceLayer*, int newIndex)> getMoveRowActions;
	std::function<Array<AddEntry>()> getAddEntries;

	void setItemIndex(SequenceLayer* layer, int newIndex, bool addToUndo = true) override;

	/** Both lists lay their rows out anew (queued: they hear it on the message thread). */
	void rowsChanged();

	class RowsUpdater : public AsyncUpdater
	{
	public:
		RowsUpdater(SequenceLayerManager& m) : manager(m) {}
		void handleAsyncUpdate() override;
		SequenceLayerManager& manager;
	};
	RowsUpdater rowsUpdater { *this };

	// Tick-driven sequences: the Sequence publishes its layers' lists anew when a layer comes or goes.
	void addItemInternal(SequenceLayer* layer, var data) override;
	void addItemsInternal(Array<SequenceLayer*> layers, var data) override;
	void removeItemInternal(SequenceLayer* layer) override;
	void removeItemsInternal(Array<SequenceLayer*> layers) override;
	void tickLayersChanged(const Array<SequenceLayer*>& added);

	virtual void createAudioLayerForFile(File f);
	virtual void createVideoLayerForFile(File f);

#if TIMELINE_UNIQUE_LAYER_FACTORY
	SequenceLayer* addItemFromData(var data, bool addToUndo = false) override;
	Array<SequenceLayer*> addItemsFromData(var data, bool addToUndo = false) override;
#endif

	
	JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SequenceLayerManager)

};