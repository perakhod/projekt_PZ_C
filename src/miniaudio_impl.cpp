// Implementacja biblioteki miniaudio (jednoplikowej) kompilowana dokładnie raz.
// Wyłączone części, których program nie używa: odtwarzanie dźwięku przez silnik,
// generatory, węzły efektów.
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_NODE_GRAPH
#define MINIAUDIO_IMPLEMENTATION

#pragma warning(push, 0)  // ostrzeżenia z cudzego nagłówka nie zasłaniają własnych
#include <miniaudio.h>
#pragma warning(pop)
