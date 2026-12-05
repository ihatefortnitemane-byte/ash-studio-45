#pragma once
// Compressao FLAC (24 bits, sem perda) do audio dos projetos, usando o codec FLAC que ja vem no JUCE.
// Instalada pela DAW ao iniciar; os testes "core" (sem JUCE) continuam gravando float32.
#include <juce_audio_formats/juce_audio_formats.h>
#include "Project.hpp"
namespace ash_codec {
// Cada canal vira um bloco FLAC mono. Retorna false (e o projeto grava float32) se houver amostras acima de 0 dBFS.
inline bool encodeFlac(const double* d,size_t n,std::vector<char>& out){
 if(!d||n==0)return false;
 double peak=0;for(size_t i=0;i<n;++i){const double v=d[i];if(!std::isfinite(v))return false;peak=std::max(peak,std::abs(v));}
 if(peak>1.0)return false;
 juce::FlacAudioFormat fmt;juce::MemoryBlock block;
 {
  auto* stream=new juce::MemoryOutputStream(block,false);
  std::unique_ptr<juce::AudioFormatWriter> w(fmt.createWriterFor(stream,44100.0,1u,24,juce::StringPairArray(),5));
  if(!w){delete stream;return false;}
  // Inteiros de 24 bits "alinhados a esquerda" (valor<<8): o FLAC grava exatamente esses 24 bits e a conversao de volta
  // e exata, entao salvar/abrir varias vezes nao acumula erro (a conversao float do JUCE acumulava ~1 LSB por ciclo).
  std::vector<int> buf(1u<<16);const int* ch[1]={buf.data()};
  for(size_t p=0;p<n;){const size_t m=std::min(buf.size(),n-p);
   for(size_t k=0;k<m;++k){long long q=std::llround(d[p+k]*8388608.0);q=std::clamp<long long>(q,-8388608,8388607);buf[k]=int(q*256);}
   if(!w->write(ch,int(m)))return false;p+=m;}
 } // o writer e destruido aqui: finaliza o FLAC dentro de "block"
 out.assign(static_cast<const char*>(block.getData()),static_cast<const char*>(block.getData())+block.getSize());
 return !out.empty();
}
inline bool decodeFlac(const char* data,size_t bytes,size_t n,std::vector<double>& out){
 juce::FlacAudioFormat fmt;auto* stream=new juce::MemoryInputStream(data,bytes,false);
 std::unique_ptr<juce::AudioFormatReader> r(fmt.createReaderFor(stream,true));
 if(!r){delete stream;return false;}
 if(r->numChannels!=1||size_t(r->lengthInSamples)!=n)return false;
 out.assign(n,0.0);std::vector<int> buf(1u<<16);int* ch[1]={buf.data()};
 for(size_t p=0;p<n;){const size_t m=std::min(buf.size(),n-p);if(!r->read(ch,1,juce::int64(p),int(m),false))return false;for(size_t k=0;k<m;++k)out[p+k]=double(buf[k])/2147483648.0;p+=m;}
 return true;
}
inline void install(){ash::io::audioEncoder=encodeFlac;ash::io::audioDecoder=decodeFlac;}
}
