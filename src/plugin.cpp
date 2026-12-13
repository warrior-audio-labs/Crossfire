#include "plugin.hpp"

Plugin* pluginInstance;

void init(Plugin* p) {
	pluginInstance = p;

	// Add modules here
	p->addModel(modelCrossfire);
	p->addModel(modelCrossfireExpander);

	// Any other plugin initialization may go here.
}
