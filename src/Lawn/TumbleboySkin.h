#ifndef PVZP_LAWN_TUMBLEBOYSKIN_H
#define PVZP_LAWN_TUMBLEBOYSKIN_H

namespace Sexy { class Image; }
class ReanimatorDefinition;

// Reskins a private copy of Zombie.reanim
void			ApplyTumbleboySkin(ReanimatorDefinition* theDefinition);
Sexy::Image*	TumbleboyHeadImage();
Sexy::Image*	TumbleboyBoardImage();
Sexy::Image*	TumbleboyCanImage();

#endif
