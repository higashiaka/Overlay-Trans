#pragma once
#include <vector>
struct whisper_context;
namespace overlaytrans { namespace speech {
void finishAlignmentInit(whisper_context*);
bool attentionPass(whisper_context*, const std::vector<int>&, int, std::vector<float>&, int&, int&);
}}
