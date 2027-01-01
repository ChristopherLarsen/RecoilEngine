/* This file is part of the Recoil engine fork of Kardashev Type One (GPL v2 or later). */
// KT1 Data: the scales of data/tables/gamedata/model_scale.json, read once a game with its first model.

#ifndef KT1_DATA_MODEL_SCALE_H
#define KT1_DATA_MODEL_SCALE_H

#include <string>

namespace KT1::Data::ModelScale {

// the scale the model file `path` is loaded at; 1 without a row or a table. Any thread (models are read ahead by workers)
float Of(const std::string& path);
// how far the whole model is raised, in the file's elmos (before its scale); 0 without one. Any thread
float SeatOf(const std::string& path);
void Reset();   // a new game reads its own table

} // namespace KT1::Data::ModelScale

#endif
