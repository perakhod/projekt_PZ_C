// Implementacja biblioteki miniaudio (jednoplikowej) kompilowana dokładnie raz.
// Wyłączone części, których program nie używa: odtwarzanie dźwięku przez silnik,
// generatory, węzły efektów.
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_NODE_GRAPH
#define MINIAUDIO_IMPLEMENTATION

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <miniaudio.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
