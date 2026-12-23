// Oyunun giriş noktası: pencere, menü, bölümler ve oyun döngüsü NebulaPlayerLib'dedir. Oyun kuralları Scripts\ altındadır.
#include "NebulaPlayer.h"

NEBULA_PREFER_DISCRETE_GPU()

int main(int argc, char** argv) { return Nebula::RunGame(argc, argv); }
