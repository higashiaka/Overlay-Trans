#include "overlaytrans/speech/AlignAtt.h"
#include "overlaytrans/speech/Transcribe.h"
#include "overlaytrans/audio/WavInput.h"
#include "overlaytrans/speech/SpeechEvidence.h"
#include <iostream>
#include <chrono>
#include <fstream>
#include <stdexcept>

using namespace overlaytrans;
void check(bool ok) { if (!ok) throw std::runtime_error("Alignment invariant"); }
int main(int argc, char** argv) try {
    std::vector<float> scores(80 * 6, 0);
    auto stable = [&](int n) { return speech::stableCount(scores,1,80,6,60,2,n,3); };
    check(stable(0)==0);
    for (int f : {10,11,12,13,14}) {
        scores[f*6+2]=1;
        scores[(f+35)*6+3]=1;
        scores[(f+10)*6+4]=1;
    }
    check(stable(0)==1 && stable(1)==1);
    scores[0]=NAN;
    check(stable(0)==0);
    check(!speech::containsText(" ! ? ... ") && !speech::containsText("！？…♪"));
    check(speech::containsText("え？") && speech::containsText("아!") && speech::containsText("1"));
    const float click[] = {0,.8f,.9f,.12f,.9f};
    const float voice[] = {0,.8f,.9f,.8f,.1f};
    check(!speech::containsVoice(click) && speech::containsVoice(voice));
    if (argc == 1) return 0;
    if (argc != 4) throw std::runtime_error("align_tests MODEL WAV align|dynamic");
    std::ifstream file(argv[2],std::ios::binary);
    auto samples=audio::readWav(file);
    speech::StreamingRecognizer stream;
    if (std::string_view(argv[3])=="align") stream=speech::loadAligned(argv[1],0,2000);
    else stream=[r=speech::loadSpeechModel(argv[1],0)("ja",2000)](auto a,auto,auto){return r(a);};
    for (int run=1;run<=2;++run) {
        auto duration=std::min(samples.size(),size_t(128000));
        std::string prefix;
        for (size_t n=16000;;n+=16000) {
            bool final=n>=duration;
            auto begin=std::chrono::steady_clock::now();
            auto text=stream(std::span(samples).first(std::min(n,duration)),run,final);
            std::cout << run << " " << n/16000 << " " << std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now()-begin).count()<<" "<<text<<std::endl;
            if (!text.empty() && std::string_view(argv[3])=="align") {
                check(text.starts_with(prefix));
                prefix=text;
            }
            if (final) break;
        }
    }
} catch(const std::exception& e) {std::cerr<<e.what()<<std::endl;return 1;}
