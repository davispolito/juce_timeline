/*
  ==============================================================================

	TriggerFades.cpp

  ==============================================================================
*/

TriggerFades::TriggerFades() :
	ControllableContainer("Fades")
{
	saveAndLoadRecursiveData = true;   // the custom curves
	editorIsCollapsed = true;

	fadeIn = addFloatParameter("Fade In", "Time the level takes to come up from the start of the block. Fades longer than the block shrink in proportion", 0, 0);
	fadeOut = addFloatParameter("Fade Out", "Time the level takes to go down to the end of the block. Fades longer than the block shrink in proportion", 0, 0);
	fadeIn->defaultUI = fadeOut->defaultUI = FloatParameter::TIME;

	const auto addShape = [this](const String& name)
	{
		auto* p = addEnumParameter(name, "Ease in starts slowly, ease out ends slowly. Custom is a curve you draw");
		p->addOption("Linear", linear)->addOption("Ease in", easeIn)->addOption("Ease out", easeOut)->addOption("S-curve", sCurve)->addOption("Custom", custom);
		return p;
	};
	inShape = addShape("Fade In Shape");
	outShape = addShape("Fade Out Shape");

	target = addTargetParameter("Alpha", "What the fades drive. The level set there by hand is what they fade up to. Empty: the Alpha of the layer above the player this trigger starts");
	target->typesFilter.add(FloatParameter::getTypeStringStatic());
}

TriggerFades::~TriggerFades()
{
	for (auto* curve : { inCurve.get(), outCurve.get() }) if (curve != nullptr) listeners.call(&Listener::fadeCurveGoes, curve);
}

BlockTransitions::Fades TriggerFades::fitted(double blockLength) const
{
	return BlockTransitions::fit({ fadeIn->doubleValue(), fadeOut->doubleValue() }, blockLength);
}

double TriggerFades::levelAt(double at, double blockLength) const
{
	const auto custom = [](Automation& curve, double progress)
	{
		const double drawn = curve.getValueAtPosition((float)progress);
		return std::isfinite(drawn) ? jlimit(0.0, 1.0, drawn) : 1.0;
	};
	const auto fades = fitted(blockLength);
	if (at < fades.in)
	{
		const double progress = at / fades.in;
		return inCurve != nullptr ? custom(*inCurve, progress) : presetProgress(inWas, progress);
	}
	if (fades.out > 0 && at > blockLength - fades.out)
	{
		const double progress = jmin(1.0, (at - (blockLength - fades.out)) / fades.out);
		return outCurve != nullptr ? custom(*outCurve, progress) : 1.0 - presetProgress(outWas, progress);
	}
	return 1.0;
}

double TriggerFades::presetProgress(Shape shape, double x)
{
	x = jlimit(0.0, 1.0, x);
	switch (shape)
	{
	case easeIn: return x * x;
	case easeOut: return x * (2.0 - x);
	case sCurve: return x * x * (3.0 - 2.0 * x);
	default: return x;
	}
}

void TriggerFades::setKeys(Automation& curve, Shape preset, bool falling)
{
	curve.clear();
	auto* first = curve.addKey(0, falling ? 1.0f : 0.0f, false);
	auto* last = curve.addKey(1, falling ? 0.0f : 1.0f, false);
	last->easingType->setValueWithData(Easing::LINEAR);
	first->easingType->setValueWithData(preset == linear ? Easing::LINEAR : Easing::BEZIER);
	auto* bezier = dynamic_cast<CubicEasing*>(first->easing.get());
	if (bezier == nullptr) return;

	// These handles are the presets' formulas exactly.
	const float up = falling ? -1.0f : 1.0f, third = 1.0f / 3.0f;
	bezier->anchor1->setPoint(third, preset == easeOut ? up * 2 * third : 0.0f);
	bezier->anchor2->setPoint(-third, preset == easeIn ? -up * 2 * third : 0.0f);
}

void TriggerFades::shapeChanged(EnumParameter* shape, Shape& was, std::unique_ptr<Automation>& curve, var& discarded, bool falling)
{
	const Shape now = shape->getValueDataAsEnum<Shape>();
	const Shape before = was;
	was = now;
	if ((now == custom) == (curve != nullptr)) return;

	if (now != custom)
	{
		discarded = curve->getJSONData();
		listeners.call(&Listener::fadeCurveGoes, curve.get());
		removeChildControllableContainer(curve.get());
		curve.reset();
		return;
	}

	curve.reset(new Automation(shape->niceName.upToLastOccurrenceOf(" ", false, false) + " Curve"));
	curve->selectItemWhenCreated = false;
	curve->length->setValue(1);
	curve->length->setControllableFeedbackOnly(true);
	const bool undoing = UndoMaster::getInstance()->isPerformingUndoRedo();
	if (undoing && discarded.isObject()) curve->loadJSONData(discarded);
	else setKeys(*curve, before == custom ? linear : before, falling);
	addChildControllableContainer(curve.get());
}

void TriggerFades::onContainerParameterChanged(Parameter* p)
{
	ControllableContainer::onContainerParameterChanged(p);
	if (p == inShape) shapeChanged(inShape, inWas, inCurve, inDiscarded, false);
	else if (p == outShape) shapeChanged(outShape, outWas, outCurve, outDiscarded, true);
}

var TriggerFades::getSavedData()
{
	const bool asNew = !isUsed() && inWas == linear && outWas == linear && target->stringValue().isEmpty();
	return asNew ? var() : getJSONData();
}

void TriggerFades::loadSavedData(var data)
{
	for (Parameter* p : std::initializer_list<Parameter*>{ fadeIn, fadeOut, inShape, outShape, target }) p->resetValue();
	if (data.isObject()) loadJSONData(data);
}
