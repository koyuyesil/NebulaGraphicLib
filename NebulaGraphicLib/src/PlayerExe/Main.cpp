// NebulaPlayer.exe: tek tıkla dışa aktarmada kullanılan hazır oynatıcı. Bütün iş NebulaPlayerLib'dedir.
#include "NebulaPlayer.h"

NEBULA_PREFER_DISCRETE_GPU()

int main(int argc, char** argv) { return Nebula::RunGame(argc, argv); }
