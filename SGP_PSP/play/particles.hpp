#pragma once
#include "../gu/scene.hpp"

namespace sgpgu {
void particles_init(Session &);
// Called with the racing lens and identity model, after the 3D geometry.
void particles_draw(Session &,const Matrix &view);
void particles_shutdown();
void particles_report(char *out,unsigned size);
}
