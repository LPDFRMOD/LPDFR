#pragma once

#include "police.h"

namespace thirdeye
{
using Actions = std::vector<contacts::ContextAction>;
using Source = Actions (*)(const Ped&);

extern bool enabled;

void load();
void save();
void setSource(Source source);
void tick(double now);
void draw();
bool capturing();
void clear();
} // namespace thirdeye
