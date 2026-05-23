#pragma once
#include <cstdint>
namespace Nebula::Input {
struct FrameInputState { bool moveW=false,moveS=false,moveA=false,moveD=false,moveQ=false,moveE=false,up=false,down=false,left=false,right=false,rollL=false,rollR=false,reset=false,toggleMode=false,togglePrimitiveSet=false,toggleWireframe=false,toggleAa=false,toggleConsole=false; float mouseDeltaX=0.0f, mouseDeltaY=0.0f; };
}
