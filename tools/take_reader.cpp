// Desktop entry point for the same 64-frame callback that the firmware adapter will feed.
#include "mic_triggers.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace mic_triggers;
namespace {
struct Capture {
    Frame origin=0;
    bool write=false;
    Engine engine;
    Capture() : engine(receive,this) {}
    static void receive(void* context,const Event& e) {
        auto& self=*static_cast<Capture*>(context);
        if (!self.write || !e.record) return;
        const char* type=e.type==Type::note_on?"on":e.type==Type::note_off?"off":"bend";
        std::cout << (e.at-self.origin) << ' ' << (e.available-self.origin) << ' ' << type
                  << ' ' << e.key << ' ' << e.velocity << ' ' << e.cents << '\n';
    }
    void quiet(unsigned blocks) {
        const opxy::i32 pcm[128]={};
        for (unsigned i=0;i<blocks;++i) engine.process(pcm);
    }
    void read(const char* path) {
        std::ifstream in(path,std::ios::binary);
        if (!in) throw std::runtime_error(std::string("Cannot open ")+path);
        unsigned char bytes[256];
        while (in.read(reinterpret_cast<char*>(bytes),sizeof bytes) || in.gcount()) {
            const unsigned size=unsigned(in.gcount());
            if (size%4) throw std::runtime_error("Partial stereo frame");
            opxy::i32 samples[128]={};
            for (unsigned i=0;i<size/2;++i) {
                int word=int(bytes[2*i]) | (int(bytes[2*i+1])<<8);
                if (word>=32768) word-=65536;
                samples[i]=word*65536;
            }
            engine.process(samples);
        }
        if (in.bad()) throw std::runtime_error("PCM input could not be read");
    }
};
}
int main(int argc,char** argv) {
    try {
        if (argc<4 || (argc-4)%2) return 2;
        const std::string mode=argv[1];
        if (mode!="bends" && mode!="notes" && mode!="hit") return 2;
        Capture capture;
        Settings s;
        s.mode=mode=="hit"?Mode::hit:Mode::hum;
        s.pitch=mode=="notes"?Pitch::notes:Pitch::bends;
        s.hear=Hear::next_pass;
        s.transpose=std::stoi(argv[2]);
        if (!capture.engine.configure(0,s) || !capture.engine.activate(0)) return 2;
        for (int i=4;i<argc;i+=2) {
            unsigned key=unsigned(std::stoul(argv[i]));
            capture.quiet(55);
            if (!capture.engine.learn(unsigned((i-4)/2))) throw std::runtime_error("Invalid training slot");
            capture.read(argv[i+1]);
            capture.quiet(55);
            if (!capture.engine.bind(key)) throw std::runtime_error("Training clip contained no accepted onset");
        }
        capture.quiet(70);
        capture.origin=capture.engine.now();
        capture.engine.set_recording(true);
        capture.write=true;
        capture.read(argv[3]);
        capture.quiet(80);
        capture.engine.disable();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n'; return 1;
    }
}
