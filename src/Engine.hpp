#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <mutex>
#include <memory>
#include <limits>
#include <cstdint>
#include <string>
#include "AshTune45.hpp"
#include <type_traits>
#include <vector>
#if defined(__SSE__)||defined(__SSE2__)
#include <xmmintrin.h>
#endif
#if defined(_MSC_VER) && (defined(_M_X64)||defined(_M_IX86))
#include <intrin.h>
#endif
namespace ash {
// Short pause used while the audio thread briefly waits for the UI to release the engine lock.
inline void cpuRelax(){
#if defined(_MSC_VER) && (defined(_M_X64)||defined(_M_IX86))
 _mm_pause();
#elif defined(__x86_64__)||defined(__i386__)
 __builtin_ia32_pause();
#elif defined(__aarch64__)||defined(__arm__)
 __asm__ __volatile__("yield");
#endif
}
constexpr int maxTracks=32, slots=10, maxMidiPatternSteps=16384;

// Single-producer/single-consumer queue for UI -> audio-thread commands.
// The producer is the message/UI thread and the consumer is the audio callback.
// One slot is intentionally left empty to distinguish full from empty. T must
// be trivially copyable: queue operations never allocate, lock, or destroy heap data.
template <typename T, size_t Capacity>
class SpscCommandQueue {
 static_assert(Capacity >= 2 && (Capacity & (Capacity - 1)) == 0,
               "SPSC queue capacity must be a power of two >= 2");
 static_assert(std::is_trivially_copyable_v<T>,
               "SPSC commands must be trivially copyable");
 std::array<T, Capacity> entries_{};
 alignas(64) std::atomic<size_t> write_{0};
 alignas(64) std::atomic<size_t> read_{0};
 static constexpr size_t mask_ = Capacity - 1;
public:
 bool push(const T& value) noexcept {
  const size_t write = write_.load(std::memory_order_relaxed);
  const size_t next = (write + 1) & mask_;
  if (next == read_.load(std::memory_order_acquire)) return false;
  entries_[write] = value;
  write_.store(next, std::memory_order_release);
  return true;
 }
 bool pop(T& value) noexcept {
  const size_t read = read_.load(std::memory_order_relaxed);
  if (read == write_.load(std::memory_order_acquire)) return false;
  value = entries_[read];
  read_.store((read + 1) & mask_, std::memory_order_release);
  return true;
 }
 bool empty() const noexcept {
  return read_.load(std::memory_order_acquire) == write_.load(std::memory_order_acquire);
 }
};
inline double db(double d){return std::exp(d*0.11512925464970229);} // ln(10)/20: == pow(10,d/20) a ~1e-15, ~5x mais rapido (R11: db() era chamado por amostra)
// Audio de clipe com copy-on-write: copiar um Clip (snapshot de undo, exportacao, duplicar) so copia um
// ponteiro; os milhoes de amostras sao compartilhados e so duplicados quando alguem EDITA o clipe.
// Leitura (size/[]/data/begin/end) nunca copia. Qualquer escrita deve passar por mut() ou pelos
// mutadores abaixo (assign/resize/push_back/insert/erase/clear), que separam a copia antes de alterar.
class AudioData {
 using Vec=std::vector<double>;
 struct Buf{Vec v;uint64_t uid=0,gen=0;};
 std::shared_ptr<Buf> p_;
 static uint64_t nextUid(){static std::atomic<uint64_t> n{1};return n.fetch_add(1);}
 static std::shared_ptr<Buf> make(Vec&& v){auto b=std::make_shared<Buf>();b->v=std::move(v);b->uid=nextUid();return b;}
 static std::shared_ptr<Buf> make(const Vec& v){auto b=std::make_shared<Buf>();b->v=v;b->uid=nextUid();return b;}
 // Toda escrita passa por aqui: separa a copia se o buffer e compartilhado e marca "gen" (cache de ondas invalida).
 Vec& own(){ if(!p_) p_=make(Vec{}); else if(p_.use_count()>1) p_=make(p_->v); else ++p_->gen; return p_->v; }
 static const Vec& emptyVec(){ static const Vec e; return e; }
public:
 using value_type=double; using const_iterator=Vec::const_iterator; using iterator=Vec::const_iterator; using size_type=size_t;
 AudioData()=default;
 AudioData(const Vec& v):p_(v.empty()?nullptr:make(v)){}
 AudioData(Vec&& v):p_(v.empty()?nullptr:make(std::move(v))){}
 AudioData& operator=(const Vec& v){ p_=v.empty()?nullptr:make(v); return *this; }
 AudioData& operator=(Vec&& v){ p_=v.empty()?nullptr:make(std::move(v)); return *this; }
 operator const Vec&() const { return vec(); }
 const Vec& vec() const { return p_?p_->v:emptyVec(); }
 size_t size() const { return p_?p_->v.size():0; }
 bool empty() const { return !p_||p_->v.empty(); }
 const double* data() const { return p_&&!p_->v.empty()?p_->v.data():nullptr; }
 const double& operator[](size_t i) const { return p_->v[i]; }
 const double& front() const { return p_->v.front(); }
 const double& back() const { return p_->v.back(); }
 const_iterator begin() const { return vec().begin(); }
 const_iterator end() const { return vec().end(); }
 const_iterator cbegin() const { return begin(); }
 const_iterator cend() const { return end(); }
 size_t capacity() const { return p_?p_->v.capacity():0; }
 bool shared() const { return p_&&p_.use_count()>1; }
 uintptr_t id() const { return p_?uintptr_t(p_->uid):0; }      // identidade do buffer (copias compartilham o mesmo id)
 uint64_t gen() const { return p_?p_->gen:0; }                 // muda a cada escrita no buffer
 Vec& mut(){ return own(); }
 void clear(){ p_.reset(); }
 void reserve(size_t n){ own().reserve(n); }
 void resize(size_t n){ if(n==size())return; own().resize(n); }
 void resize(size_t n,double v){ if(n==size())return; own().resize(n,v); }
 void assign(size_t n,double v){ p_=n?make(Vec(n,v)):nullptr; }
 template<class It,class=std::enable_if_t<!std::is_integral_v<It>>> void assign(It a,It b){ Vec v(a,b); p_=v.empty()?nullptr:make(std::move(v)); }
 void push_back(double v){ own().push_back(v); }
 void swap(AudioData& o){ p_.swap(o.p_); }
 void swap(Vec& v){ Vec t=vec(); Vec n=std::move(v); v=std::move(t); *this=std::move(n); }
 const_iterator erase(const_iterator a,const_iterator b){ auto ia=a-vec().begin(),ib=b-vec().begin(); auto& v=own(); return v.erase(v.begin()+ia,v.begin()+ib); }
 const_iterator erase(const_iterator a){ return erase(a,a+1); }
 const_iterator insert(const_iterator pos,double v){ auto i=pos-vec().begin(); auto& x=own(); return x.insert(x.begin()+i,v); }
 const_iterator insert(const_iterator pos,size_t n,double v){ auto i=pos-vec().begin(); auto& x=own(); return x.insert(x.begin()+i,n,v); }
 template<class It,class=std::enable_if_t<!std::is_integral_v<It>>> const_iterator insert(const_iterator pos,It a,It b){ auto i=pos-vec().begin(); auto& x=own(); return x.insert(x.begin()+i,a,b); }
 bool operator==(const AudioData& o) const { return vec()==o.vec(); }
};
struct Clip { std::string name; double rate=44100, start=0; AudioData l,r; bool midiClip=false; int midiPatternIndex=-1; double midiDuration=0,midiTempo=120; double duration() const {return midiClip?std::max(0.0,midiDuration*60.0/std::max(1.0,midiTempo)):(rate>0?double(l.size())/rate:0.);} };
enum class FX { Empty, Compressor, SoftClipper, Limiter, Saturation, EQ, Echo, Gate, Reverb, Chorus, DeEsser, StereoWidth, Tremolo, AutoPan, Bitcrusher, Cassette, BassEnhancer, VocalEnhancer, TiltEQ, OptoCompressor, FETCompressor, VCACompressor, Multiband, PitchCorrection, PlateReverb, HallReverb, PingPong, TapeDelay, Flanger, TubeDrive, ConsoleEQ, PitchShift };
constexpr int fxCount=int(FX::PitchShift)+1;
inline bool compModel(FX t){return t==FX::Compressor||t==FX::OptoCompressor||t==FX::FETCompressor||t==FX::VCACompressor;}
inline bool reverbModel(FX t){return t==FX::Reverb||t==FX::PlateReverb||t==FX::HallReverb;}
struct Band {double hz=1000,gain=0,q=1; int type=0; double b0=1,b1=0,b2=0,a1=0,a2=0,z1[2]{},z2[2]{}; double kHz=-1,kGain=0,kQ=0,kSr=0; int kType=-99;};
constexpr int hostBlock=512;
struct ExternalProcessor {
 virtual ~ExternalProcessor()=default;
 virtual void process(double* l,double* r,int n,double position,double bpm,int numerator,int denominator,bool playing)=0;
 virtual std::vector<uint8_t> state()=0;
 virtual void prepare(double sr)=0;
 virtual void reset()=0;
 virtual int parameterCount() const { return 0; }
 virtual std::string parameterName(int) const { return {}; }
 virtual void setParameterNormalized(int,double) {}
};
struct AshMbPostEq { double hz, gain, q; };
// R25: CORRECAO CIRURGICA (post-EQ) — 6 peaking biquads (type 0) aplicados a
// SAIDA somada do multiband, DEPOIS da compressao e ANTES do post-gain. Corrige
// a resposta SISTEMATICA do nativo vs o AU, calibrada na vocal REAL (ancora
// 0.3.32): dip 250-315 Hz -3,65/-3,83 dB, sub 50 Hz -4,00 dB, 630 Hz +1,87 dB,
// 2500-3150 Hz +1,39/+1,78 dB. Medido DIRETAMENTE na vocal real (EQ aplicado
// ao ash32_real.wav): dip -> +0,03/-0,30 dB; sub 50 Hz -> -1,80 dB; 630 Hz ->
// +0,53 dB; 2500/3150 Hz -> +0,39/+0,66 dB; desvio total 1/3-oitava 33,66 ->
// 11,07 dB; SEM novos residuos; GR total 0,56 -> 0,80 dB; geral -31,87 (AU
// -31,86); air -0,06; crest 26,34 (+0,20 dB vs 0.3.32). Aplica-se a TODOS os
// presets (propriedade do DSP nativo, nao do WILL). O LR6 foi avaliado e
// REJEITADO no R25 (piora o dip p/ -5,27 dB e o GR p/ 1,00 dB). Detalhes e
// numeros em ASH45-PATCH-NOTES-ROUND25.txt. Editar so esta tabela.
// R26: + 6a banda (180 Hz -1,20 dB Q 3,0) — corta a saia do boost de 280 Hz
// em 160-200 Hz (+1,46/+1,32 dB no trecho alto do 0.3.35, +0,89/+0,85 dB na
// musica inteira). Medido diretamente na vocal real (EQ aplicado ao
// ash35_real.wav e ao ash32_real.wav): saia -> +0,70/+0,52 dB (trecho) e
// +0,14/+0,12 dB (musica); GR total 0,80 -> 0,28 dB (musica); desvio total
// 11,07 -> 9,88 dB; dip preservado (-0,18/-0,41 dB); sub preservado (-1,81 dB).
// Os comps por banda NAO mudaram (o aumento de B1 +0,9 dB e o corte de B4
// foram avaliados e REJEITADOS no R26: B1 +0,9 cria residuos novos em
// 80/100 Hz e piora o desvio total; B4 -0,5/-1,0 melhora o trecho alto mas
// quebra a musica inteira — GR total 1,09/1,49 dB e air/highs +0,34/+0,74 dB).
// Detalhes em ASH45-PATCH-NOTES-ROUND26.txt.
inline constexpr AshMbPostEq ashMbPostEq[6]{
 {65, 4.90, 2.5},   // sub profundo (50-100 Hz): estreito p/ nao levantar 125-200 Hz
 {280, 4.10, 1.5},  // dip 250-315 Hz
 {700, -2.30, 1.5}, // bump 630/800 Hz
 {2800, -1.60, 1.5},// medios-altos 2500-3150 Hz
 {1500, 1.00, 1.0}, // preenche 1000-2000 Hz (saia dos cortes vizinhos)
 {180, -1.20, 3.0}, // R26: saia do boost de 280 Hz em 160-200 Hz (estreito p/ nao tocar o dip nem 100 Hz)
};
struct Insert {FX type=FX::Empty; double amount=0, env=0; bool bypass=false; std::array<double,4> p{}; std::array<Band,8> bands{}; int soloBand=-1; int presetId=1; std::vector<double> dl,dr; std::vector<float> aux; size_t cursor=0; double phase=0,lowL=0,lowR=0,gr=0,heldL=0,heldR=0; std::array<double,4> revL{},revR{},revFbL{},revFbR{};std::array<size_t,4> revDelayL{},revDelayR{};double revDamp=.2;std::vector<double> spectrum; size_t spectrumPos=0; double spectrumRate=44100; std::array<double,4> mbEnv{},mbGR{}; /* R18: detector de PICO (R12) — mbEnv e o envelope de pico por banda; o estado do detector RMS por janela do R17 (mbPowHist/mbPowIdx/mbPowSum) e do RMS one-pole do R16 (mbEnv2) foi removido */ std::array<std::array<double,2>,3> mbLow{}; std::array<double,4> mbComp{},mbEq{}; std::array<Band,12> mbX{}; /* Ash Multiband (R12): comp amount / EQ por banda + 12 biquads LR4 (3 crossovers x LP,LP,HP,HP; type 4=LP, 3=HP) */ std::array<Band,6> mbPostEq{}; /* R25/R26: 6 peaking biquads (type 0) da correcao cirurgica — ver ashMbPostEq */ double pitchRatio=1,pitchTarget=1,pitchHz=0,pitchPhase=.25,pitchConfidence=0,pitchMix=0; size_t pitchCount=0,pitchHold=0; bool pitchBusy=false; size_t pitchDecCount=0,pitchSince=0,pitchAccN=0,pitchLag=0; double pitchAcc=0; AshTuneSlot tune; std::string externalDescription,externalName; std::vector<uint8_t> externalState; std::shared_ptr<ExternalProcessor> external; bool occupied() const {return type!=FX::Empty||!externalDescription.empty();}};
inline Insert makeInsert(FX type){Insert f;f.type=type;switch(type){case FX::Compressor:f.amount=-24;f.p={4,10,120,0};break;case FX::SoftClipper:f.p={-1,65,0,0};break;case FX::Limiter:f.p={-1,80,0,0};break;case FX::Saturation:f.amount=3;break;case FX::EQ:{double hz[]={60,120,250,500,1000,2500,6000,12000};for(int i=0;i<8;i++)f.bands[i].hz=hz[i];f.spectrum.assign(1024,0.0);break;}case FX::Echo:f.amount=250;f.p={30,25,0,0};break;case FX::Gate:f.amount=-45;f.p={100,5,0,0};break;case FX::Reverb:f.amount=1.7;f.p={20,25,0,0};break;case FX::Chorus:f.amount=.8;f.p={8,35,0,0};break;case FX::DeEsser:f.amount=6500;f.p={-24,50,0,0};break;
case FX::StereoWidth:f.amount=100;break;case FX::Tremolo:f.amount=4;f.p={50,100,0,0};break;case FX::AutoPan:f.amount=.5;f.p={60,0,0,0};break;case FX::Bitcrusher:f.amount=12;f.p={2,50,0,0};break;case FX::Cassette:f.amount=4;f.p={6500,20,40,0};break;case FX::BassEnhancer:f.amount=120;f.p={3,0,0,0};break;case FX::VocalEnhancer:f.amount=3000;f.p={3,20,0,0};break;case FX::TiltEQ:f.amount=1000;f.p={0,0,0,0};break;
case FX::OptoCompressor:f.amount=-22;f.p={3,25,220,2};break;case FX::FETCompressor:f.amount=-22;f.p={4,2,70,2};break;case FX::VCACompressor:f.amount=-18;f.p={2,15,100,0};break;
case FX::Multiband:{f.amount=0;f.p={20,40,0,0};double hz[]={200,1000,5000,12000};for(int i=0;i<4;i++){f.bands[i].hz=hz[i];f.bands[i].gain=-18;f.bands[i].q=30;f.mbComp[i]=6;f.mbEq[i]=0;}for(int k=0;k<12;k++){f.mbX[k].q=0.7071067811865476;f.mbX[k].type=(k%4<2)?4:3;}for(int k=0;k<6;k++){f.mbPostEq[k].hz=ashMbPostEq[k].hz;f.mbPostEq[k].gain=ashMbPostEq[k].gain;f.mbPostEq[k].q=ashMbPostEq[k].q;f.mbPostEq[k].type=0;}break;}
case FX::PitchCorrection:f.amount=75;f.p={45,0,0,35};break;
case FX::PlateReverb:f.amount=1.8;f.p={30,22,0,0};break;case FX::HallReverb:f.amount=3.2;f.p={35,28,0,0};break;
case FX::PingPong:f.amount=375;f.p={40,30,0,0};break;case FX::TapeDelay:f.amount=280;f.p={35,30,0,0};break;case FX::Flanger:f.amount=.4;f.p={3,35,0,0};break;
case FX::TubeDrive:f.amount=4;f.p={50,0,0,0};break;case FX::ConsoleEQ:f.amount=2;f.p={0,-1,0,0};break;case FX::PitchShift:f.amount=0;f.p={100,0,0,0};f.dl.resize(65536);f.dr.resize(65536);break;default:break;}if(type==FX::PitchCorrection){f.dl.resize(65536);f.dr.resize(65536);f.aux.resize(4352);f.tune.dsp=std::make_unique<AshTune45>();f.tune.dsp->prepare(44100.0);}if(type==FX::Echo||reverbModel(type)||type==FX::Chorus||type==FX::PingPong||type==FX::TapeDelay||type==FX::Flanger){f.dl.resize(384001);f.dr.resize(384001);}return f;}
// ---- Ash Multiband: preset "WILL" (Round 13) ---------------------------------
// Preset do AUMultibandCompressor da Apple que o Ricardo usa nas vocais estilo
// Lil Peep (GarageBand, preset "WILL"). Valores EXATOS decodificados do arquivo
// WILL.aupreset (~/Library/Audio/Presets/Apple/AUMultibandCompressor/WILL.aupreset):
// plist XML com um blob "data" de 31 pares (UInt32 id, Float32 valor), big-endian.
// Ids AU: 0 pre-gain, 1 post-gain, 2-4 crossovers, 5-8 thresholds, 9-12 headroom,
// 13 attack (s), 14 release (s), 15-18 comp amount, 19-22 EQ (ausentes = 0 dB);
// ids 1000-4000 = 0 e 5000-12000 = -120 dB sao estado interno, inertes.
// B2 = -53.97 dB (o Ricardo lembrava -59 de memoria; o arquivo vence).
// Comp amount: o arquivo WILL.aupreset traz 0 em TODAS as bandas — e o R13
// concluiu dai que a lei NAO era limitada pelo comp. A medicao A/B na vocal
// REAL (0.3.24-0.3.29) PROVOU o contrario: a lei limitada do R12 (GR maxima =
// comp) foi a mais proxima do AU em TODAS as metricas (erro total de GR 12,2 dB
// vs 18,8/19,1/26,5 dB das leis nao limitadas), e comp = 0 na lei limitada
// daria GR = 0 — nenhuma compressao — o que o AU claramente nao faz. O valor
// 0 do arquivo pode significar "default" ou a lei do AU pode nao ser a lei
// limitada; o que vale e a medicao. Por isso o comp aqui NAO e o valor do
// arquivo: e um parametro de CALIBRACAO da lei, por banda, ajustado pela
// ancora 0.3.24 (lei limitada, comp 12, detector de pico) + otimizacao
// conjunta nas medicoes A/B reais: R18 deu B1 12,8 / B2 21,6 / B3 14,2 /
// B4 11,5 dB (erro total previsto 0,33 dB), mas a vocal REAL com o 0.3.30
// mediu GRs 9,42/16,24/13,77/8,60 dB (erro total 8,92 dB) — a reconstrucao
// superestima o GR por um fator medido de 1,51/1,15/1,06/0,91 por banda.
// R19 recalibra A PARTIR DA ANCORA 0.3.30 (GR escala ~linearmente com o
// comp na lei limitada) + otimizacao conjunta com os fatores de
// transferencia aplicados: B1 20,7 / B2 25,4 / B3 15,1 / B4 10,8 dB
// (erro total previsto, corrigido, 0,33 dB; niveis de saida -42,11/-37,73/
// -35,52/-38,65 vs AU -42,09/-37,81/-35,54/-38,44; GRs previstos 14,15/
// 18,67/14,58/7,94 vs AU 14,13/18,75/14,60/7,73). A vocal REAL com o 0.3.31
// mediu GRs 15,97/18,10/14,35/8,27 dB (erro total 3,28 dB — B1 passou 1,84 dB
// do alvo; o fator de transferencia 1,51 estava um pouco agressivo). R20
// recalibra A PARTIR DAS DUAS ANCORAS REAIS (0.3.30: comps 12,8/21,6/14,2/
// 11,5 -> GRs 9,42/16,24/13,77/8,60; 0.3.31: comps 20,7/25,4/15,1/10,8 ->
// GRs 15,97/18,10/14,35/8,27) + otimizacao conjunta com os fatores de
// transferencia RE-MEDIDOS no ponto 0.3.31 (1,34/1,19/1,08/0,87 — o fator
// depende do comp: B1 cai quando o comp sobe, o GR satura perto do cap):
// B1 18,5 / B2 27,2 / B3 15,5 / B4 9,7 dB (erro total previsto, corrigido,
// 0,34 dB; niveis -42,22/-37,77/-35,45/-38,36 vs AU -42,09/-37,81/-35,54/
// -38,44; GRs previstos 14,26/18,71/14,51/7,65 vs AU 14,13/18,75/14,60/
// 7,73; geral -31,82 vs AU -31,86). A interpolacao linear direta das duas
// ancoras concorda (erro 0,28 dB). O usuario pode mexer no
// knob Comp Amount por banda (0..30 dB — estendido no R19 p/ o B2 = 25,4
// dB caber; o B2 = 27,2 dB do R20 cabe no mesmo range); estes sao o ponto
// de partida calibrado. O enigma "comp = 0
// no arquivo" continua ABERTO (ver ASH45-PATCH-NOTES-ROUND20.txt).
// Headroom 30 dB, attack 20 ms, release 40 ms, pre/post 0 dB (valores do arquivo).
// Editar so esta tabela: factoryInsert() (FactoryPresets.hpp) a aplica.
struct AshMbPreset { double attack, release, pre, post; double xover[3]; double thr[4]; double head, comp[4], eq; }; // R18: comp POR BANDA — parametro de calibracao da lei (ver ashMbWill)
inline constexpr AshMbPreset ashMbWill{20, 40, 0, 0, {200, 900, 4000}, {-68.91, -53.97, -51.33, -51.84}, 30, {18.5, 27.2, 15.5, 9.7}, 0};
// (R25: a correcao cirurgica post-EQ — ashMbPostEq — esta definida antes de
// struct Insert, acima, porque makeInsert() a usa.)
// R18: REVERSAO das rounds 13-17. A lei NAO limitada (soft-knee, R13) + o piso
// de threshold -53 dB (R15) + o detector RMS one-pole (R16) + o detector RMS
// por janela 480 ms (R17) foram TODOS na direcao errada na vocal real:
// 0.3.27/0.3.28/0.3.29 ficaram MAIS longe do AU que o 0.3.24 (erro total de GR
// 18,8/19,1/26,5 dB vs 12,2 dB do 0.3.24). Causas, provadas pela tabela A/B:
// (1) a vocal real tem over EFETIVO pequeno (bursts esparsos/gated): a lei nao
// limitada GR = over^2/(over+head) e ~over^2/head em over pequeno — muito mais
// suave que a lei limitada GR = comp*over/head (linear) — e por isso ela
// sub-comprime B1/B2 na vocal real, apesar de GRs maiores em regime;
// (2) detectores LENTOS leem MAIS BAIXO numa vocal esparsa (a janela de 480 ms
// e diluida pelos gaps) e dao MENOS GR, nao mais — a janela fez o GR CAIR em
// todas as bandas (B1 4,85 -> 2,88 dB); o detector tem que ser RAPIDO (pico);
// (3) harness sinteticos (senos, sinais dinamicos sinteticos, pseudo-dry) NAO
// transferem p/ a vocal real (superestimam o GR em 3-11 dB) — a calibracao
// primaria e a tabela A/B real, em especial a ancora 0.3.24. O piso -53 dB
// (ashMbEffThr) foi REMOVIDO: o teste de variante mostrou que ele piora B1
// em +1,15 dB e nao ajuda nada (B2, thr -53,97, quase nao muda por estar
// capado). O threshold efetivo volta a ser o threshold da banda, direto.
// A lei volta a ser a LIMITADA do R12 + detector de PICO (ver o caso Multiband
// em effectBlock). Detalhes e numeros em ASH45-PATCH-NOTES-ROUND18.txt.
inline void applyAshMbPreset(Insert& f, const AshMbPreset& p){
 f.p[0]=p.attack; f.p[1]=p.release; f.p[2]=p.pre; f.p[3]=p.post;
 for(int b=0;b<3;b++) f.bands[b].hz=p.xover[b];
 for(int b=0;b<4;b++){ f.bands[b].gain=p.thr[b]; f.bands[b].q=p.head; f.mbComp[b]=p.comp[b]; f.mbEq[b]=p.eq; }
}
inline std::vector<float> ashMbWillValues(){ // 17 floats no layout de preset do Multiband (ver FactoryPresets.hpp)
 return {float(ashMbWill.attack), float(ashMbWill.release), float(ashMbWill.pre), float(ashMbWill.post),
  float(ashMbWill.xover[0]), float(ashMbWill.xover[1]), float(ashMbWill.xover[2]),
  float(ashMbWill.thr[0]), float(ashMbWill.thr[1]), float(ashMbWill.thr[2]), float(ashMbWill.thr[3]),
  float(ashMbWill.head), float(ashMbWill.comp[0]), float(ashMbWill.comp[1]), float(ashMbWill.comp[2]), float(ashMbWill.comp[3]), float(ashMbWill.eq)};
}
// Cria/reajusta o motor A$H Tune 45 de um insert para a taxa de amostragem real
// (chamado fora da thread de audio: ao abrir o dispositivo, carregar/duplicar etc.).
inline int insertLatency(const Insert& f){ return (!f.bypass&&f.type==FX::PitchCorrection&&f.tune.dsp)?f.tune.dsp->latencySamples():0; }
inline void prepareTune(Insert& f,double sr){
 if(f.type!=FX::PitchCorrection)return;
 const double rate=std::clamp(sr,8000.0,384000.0);
 if(!f.tune.dsp||f.tune.dsp->sampleRate()!=rate){f.tune.dsp=std::make_unique<AshTune45>();f.tune.dsp->prepare(rate);}
}
inline void coefficients(Band& b,double sr,int forced=-1){const int ty=forced>=0?forced:b.type;if(b.kType==ty&&b.kHz==b.hz&&b.kGain==b.gain&&b.kQ==b.q&&b.kSr==sr)return; // cached: parameters unchanged
double w=6.28318530718*std::clamp(double(b.hz),20.,sr*.45)/sr,c=std::cos(w),a=std::sin(w)/(2*std::max(.1,b.q)),A=std::pow(10.,b.gain/40.),v=2*std::sqrt(A)*a;double b0=1,b1=0,b2=0,a0=1,a1=0,a2=0;switch(forced>=0?forced:b.type){case 0:b0=1+a*A;b1=-2*c;b2=1-a*A;a0=1+a/A;a1=-2*c;a2=1-a/A;break;case 1:b0=A*((A+1)-(A-1)*c+v);b1=2*A*((A-1)-(A+1)*c);b2=A*((A+1)-(A-1)*c-v);a0=(A+1)+(A-1)*c+v;a1=-2*((A-1)+(A+1)*c);a2=(A+1)+(A-1)*c-v;break;case 2:b0=A*((A+1)+(A-1)*c+v);b1=-2*A*((A-1)+(A+1)*c);b2=A*((A+1)+(A-1)*c-v);a0=(A+1)-(A-1)*c+v;a1=2*((A-1)-(A+1)*c);a2=(A+1)-(A-1)*c-v;break;case 3:b0=(1+c)/2;b1=-(1+c);b2=b0;a0=1+a;a1=-2*c;a2=1-a;break;case 4:b0=(1-c)/2;b1=1-c;b2=b0;a0=1+a;a1=-2*c;a2=1-a;break;case 5:b0=1;b1=-2*c;b2=1;a0=1+a;a1=-2*c;a2=1-a;break;case 6:b0=a;b2=-a;a0=1+a;a1=-2*c;a2=1-a;break;}b.b0=b0/a0;b.b1=b1/a0;b.b2=b2/a0;b.a1=a1/a0;b.a2=a2/a0;b.kType=ty;b.kHz=b.hz;b.kGain=b.gain;b.kQ=b.q;b.kSr=sr;}
inline double filter(Band& b,double x,int ch){double y=b.b0*x+b.z1[ch];b.z1[ch]=b.b1*x-b.a1*y+b.z2[ch];b.z2[ch]=b.b2*x-b.a2*y;return y;}

struct Point {double time=0; double value=0;};
struct Lane {int target=0; std::vector<Point> points;};
struct Send {int dest=-1; double gain=-12; int slot=-1;};
struct MidiPattern;
struct InstrumentRenderer {
 virtual ~InstrumentRenderer()=default;
 virtual bool render(const MidiPattern& pattern,double startBeat,double bpm,int n,float* left,float* right)=0;
 virtual void prepare(double sampleRate)=0;
 virtual void reset()=0;
 virtual std::vector<uint8_t> state()=0;
 virtual void liveNote(int /*pitch*/,int /*velocity*/,bool /*on*/){} // nota tocada ao vivo (teclado MIDI); thread-safe
};
// Liga flush-to-zero/denormals-are-zero durante o render (x86): evita picos de CPU quando caudas de reverb/filtros
// decaem ate numeros denormais. Restaura o estado original ao sair.
struct DenormalGuard{
#if defined(__SSE__)||defined(__SSE2__)||defined(_M_X64)||defined(_M_IX86)
 unsigned saved; DenormalGuard():saved(_mm_getcsr()){_mm_setcsr(saved|0x8040u);} ~DenormalGuard(){_mm_setcsr(saved);}
#else
 DenormalGuard(){}
#endif
 DenormalGuard(const DenormalGuard&)=delete; DenormalGuard& operator=(const DenormalGuard&)=delete;
};
// Compensacao de latencia (PDC): efeitos com latencia (ex.: A$H Tune 45, ~93 ms) atrasam a faixa; as demais
// faixas recebem o mesmo atraso para ficarem alinhadas. O buffer circular so e alocado quando a faixa precisa.
struct PdcSlot {
 std::vector<double> l,r; size_t w=0; bool active=false;
 PdcSlot()=default; PdcSlot(const PdcSlot&){} PdcSlot& operator=(const PdcSlot&){l.clear();r.clear();w=0;active=false;return *this;}
 PdcSlot(PdcSlot&&) noexcept=default; PdcSlot& operator=(PdcSlot&&) noexcept=default;
};
inline void pdcApply(PdcSlot& s,double* l,double* r,int count,int delay){
 if(delay<=0){ if(s.active){std::fill(s.l.begin(),s.l.end(),0.);std::fill(s.r.begin(),s.r.end(),0.);s.active=false;} return; }
 size_t need=64; while(need<size_t(delay)+size_t(count)+1)need<<=1;
 if(s.l.size()<need){s.l.assign(need,0.);s.r.assign(need,0.);s.w=0;}
 const size_t mask=s.l.size()-1;
 for(int i=0;i<count;++i){ s.l[s.w]=l[i];s.r[s.w]=r[i]; const size_t rd=(s.w+s.l.size()-size_t(delay))&mask; l[i]=s.l[rd];r[i]=s.r[rd]; s.w=(s.w+1)&mask; }
 s.active=true;
}
struct Track {std::string name; std::vector<Clip> clips; double gain=0, pan=0; bool mute=false, solo=false; std::array<Insert,slots> fx{}; int kind=0,output=-1; std::vector<Send> sends; std::vector<Lane> automation; int busNumber=0; uint32_t colour=0; PdcSlot pdc; bool samplerTrack=false,samplerLoaded=false; int midiPatternIndex=-1,samplerRoot=60; double samplerGain=.8; double samplerAttackMs=5.0,samplerHoldMs=0.0,samplerDecayMs=50.0,samplerSustain=1.0,samplerReleaseMs=50.0; bool samplerCutSelf=false; Clip samplerSample; std::string instrumentDescription,instrumentName; std::vector<uint8_t> instrumentState; std::shared_ptr<InstrumentRenderer> instrument;};
// Musical data is kept separate from audio clips so existing audio-track behaviour
// and routing remain unchanged. Beats are quarter-note based.
struct MidiNote { double startBeat=0.0, lengthBeats=1.0; int pitch=60; uint8_t velocity=100; bool slide=false; }; // slide=true: FL-style slide note - glide from the previous note's pitch, do not retrigger (sampler tracks)
struct StepCell { bool active=false; uint8_t velocity=100; };
// Canal do Rack (kit de bateria): cada canal toca UM sample quando chega uma nota com o seu "pitch" (padrao: pads GM, kick 36, snare 38...). Os passos do Rack sao apenas uma visao das notas do padrao (piano roll e Rack editam as mesmas notas).
// "steps" so existe para abrir projetos antigos (formato <= v14): na abertura viram notas.
struct InstrumentChannel { std::string name="Instrument"; double gain=0.0, pan=0.0; std::array<StepCell,64> steps{};
 int pitch=-1; bool mute=false; std::string sampleName; double sampleRate=44100.0; AudioData sampleL,sampleR;
 // Pitch padrao por posicao: pads GM (kick 36, snare 38, hat fechado 42, hat aberto 46, toms...); a partir do 17o canal segue 52, 53...
 int pitchFor(size_t index) const { static constexpr int pads[16]={36,38,42,46,45,48,50,49,39,37,40,41,43,44,47,51}; if(pitch>=0)return pitch; return index<16?pads[index]:std::min(127,52+int(index-16)); } };
struct MidiPattern { std::string name="Pattern 1"; int lengthSteps=16, stepsPerBeat=4; std::vector<InstrumentChannel> channels; std::vector<MidiNote> notes; };
// Kit padrao sintetizado (kick, snare, hat fechado, hat aberto) para o Rack tocar assim que o projeto e criado.
inline void fillDefaultKit(MidiPattern& p,double sr=44100.0){
 uint32_t seed=12345u;auto noise=[&]{seed=seed*1664525u+1013904223u;return double((seed>>8)&0xffff)/32768.0-1.0;};
 const double twoPi=6.283185307179586;p.channels.clear();
 auto add=[&](const char* name,std::vector<double> v){InstrumentChannel c;c.name=name;c.sampleName=std::string(name)+" (default)";c.sampleRate=sr;c.sampleL=std::move(v);p.channels.push_back(std::move(c));};
 {std::vector<double> v(size_t(sr*.38));double ph=0;for(size_t i=0;i<v.size();++i){const double t=double(i)/sr;ph+=twoPi*(48.0+120.0*std::exp(-t*28.0))/sr;v[i]=std::sin(ph)*std::exp(-t*8.5)*.95;}add("Kick",std::move(v));}
 {std::vector<double> v(size_t(sr*.26));double prev=0;for(size_t i=0;i<v.size();++i){const double t=double(i)/sr,x=noise();const double hp=x-prev*.6;prev=x;v[i]=(hp*std::exp(-t*20.0)*.55+std::sin(twoPi*185.0*t)*std::exp(-t*28.0)*.45);}add("Snare",std::move(v));}
 {std::vector<double> v(size_t(sr*.07));double prev=0;for(size_t i=0;i<v.size();++i){const double t=double(i)/sr,x=noise();v[i]=(x-prev)*std::exp(-t*65.0)*.55;prev=x;}add("Closed Hat",std::move(v));}
 {std::vector<double> v(size_t(sr*.4));double prev=0;for(size_t i=0;i<v.size();++i){const double t=double(i)/sr,x=noise();v[i]=(x-prev)*std::exp(-t*8.0)*.45;prev=x;}add("Open Hat",std::move(v));}
}
inline double samplerEnvelopeLevel(double elapsed,double noteDuration,double attackMs,double holdMs,double decayMs,double sustain,double releaseMs){if(elapsed<0||elapsed>=noteDuration+releaseMs*.001)return 0.0;const double attack=std::max(0.0,attackMs)*.001,hold=std::max(0.0,holdMs)*.001,decay=std::max(0.0,decayMs)*.001,rel=std::max(0.0,releaseMs)*.001,s=std::clamp(sustain,0.0,1.0);auto stage=[&](double x){if(attack>0&&x<attack)return x/attack;x-=attack;if(x<hold)return 1.0;x-=hold;if(decay>0&&x<decay)return 1.0+(s-1.0)*(x/decay);return s;};if(elapsed<noteDuration)return stage(elapsed);double atOff=stage(noteDuration);return rel>0?atOff*std::max(0.0,1.0-(elapsed-noteDuration)/rel):0.0;}
inline double samplerNoteOffBeat(const std::vector<MidiNote>& notes,size_t index,bool cutSelf){if(index>=notes.size())return 0.0;double off=notes[index].startBeat+notes[index].lengthBeats;if(cutSelf){size_t next=index+1;while(next<notes.size()&&notes[next].startBeat<=notes[index].startBeat+1e-9)++next;if(next<notes.size())off=std::min(off,notes[next].startBeat);}return off;}
// ---- Export / tail end ---------------------------------------------------------
// End of a MIDI clip including note tails, so an export (or live playback) does
// not cut a sampler sample, a drum sample or a VST release/reverb tail short.
// Sampler: the voice is gated by the note length (see Engine::render), so it
// ends at note-off + release, or at the end of the sample, whichever is first.
// Rack: channel sample length at 1x (one-shot, not gated). Instrument: note
// length + 0.75 s release tail.
inline double midiClipTailEnd(const Track& t,const MidiPattern& pat,const Clip& c,double bpm){
 double end=c.start+c.duration();const double secPerBeat=60.0/std::clamp(bpm,40.0,240.0);
 for(size_t ni=0;ni<pat.notes.size();++ni){
  const auto& note=pat.notes[ni];
  const double onset=c.start+note.startBeat*secPerBeat;
  if(t.samplerTrack&&t.samplerLoaded&&!t.samplerSample.l.empty()){
   const double ratio=std::pow(2.0,(double(note.pitch)-double(t.samplerRoot))/12.0);
   const double sampleEnd=onset+double(t.samplerSample.l.size())/std::max(1.0,t.samplerSample.rate)/std::max(.001,ratio);
   const double gatedEnd=c.start+samplerNoteOffBeat(pat.notes,ni,t.samplerCutSelf)*secPerBeat+std::clamp(t.samplerReleaseMs,0.0,10000.0)*.001;
   end=std::max(end,std::min(sampleEnd,gatedEnd));
  }else if(t.instrument){
   end=std::max(end,onset+note.lengthBeats*secPerBeat+0.75);
  }else{
   int ci=-1;for(size_t q=0;q<pat.channels.size();++q)if(pat.channels[q].pitchFor(q)==note.pitch){ci=int(q);break;}
   if(ci>=0){const auto& ch=pat.channels[size_t(ci)];if(!ch.sampleL.empty())end=std::max(end,onset+double(ch.sampleL.size())/std::max(1.0,ch.sampleRate));}
  }
 }
 return end;
}
inline double projectEndSeconds(const std::vector<Track>& tracks,const std::vector<MidiPattern>& patterns,double bpm){
 double end=0;for(const auto& t:tracks)for(const auto& c:t.clips){end=std::max(end,c.start+c.duration());if(c.midiClip&&c.midiPatternIndex>=0&&c.midiPatternIndex<int(patterns.size()))end=std::max(end,midiClipTailEnd(t,patterns[size_t(c.midiPatternIndex)],c,bpm));}return end;
}
// Glide (slide) helpers: exponential-in-ratio glide from ratioFrom to ratioTo
// over `duration` seconds. Returns the sample-position advance (in samples) for
// `elapsed` seconds of glide, and the instantaneous ratio at that moment.
inline double glideAdvance(double ratioFrom,double ratioTo,double duration,double elapsed,double sampleRate){
 if(elapsed<=0||duration<=0)return 0.0;elapsed=std::min(elapsed,duration);
 if(std::abs(ratioTo-ratioFrom)<1e-9)return ratioFrom*elapsed*sampleRate;
 const double k=ratioTo/ratioFrom,lk=std::log(k);
 if(std::abs(lk)<1e-9)return ratioFrom*elapsed*sampleRate;
 return ratioFrom*duration*(std::pow(k,elapsed/duration)-1.0)/lk*sampleRate;
}
inline double glideRatioAt(double ratioFrom,double ratioTo,double duration,double elapsed){
 if(elapsed<=0||duration<=0)return ratioFrom;elapsed=std::min(elapsed,duration);
 return ratioFrom*std::pow(ratioTo/ratioFrom,elapsed/duration);
}


// Move an occupied insert and shift the intervening slots, preserving the complete
// processor objects (including external VST instances and their state).
constexpr int externalParameterTargetBase=400, externalParameterStride=256;
inline int remapInsertSlot(int slot,int from,int to){
 if(slot==from)return to;
 if(from<to&&slot>from&&slot<=to)return slot-1;
 if(to<from&&slot>=to&&slot<from)return slot+1;
 return slot;
}
inline bool moveInsert(Track& t,int from,int to){
 if(from<0||from>=slots||to<0||to>=slots||from==to||!t.fx[size_t(from)].occupied())return false;
 if(from<to)std::rotate(t.fx.begin()+from,t.fx.begin()+from+1,t.fx.begin()+to+1);
 else std::rotate(t.fx.begin()+to,t.fx.begin()+from,t.fx.begin()+from+1);
 for(auto& lane:t.automation){
  int slot=-1,base=0,stride=0;
  if(lane.target>=2&&lane.target<2+slots*5){slot=(lane.target-2)/5;base=2;stride=5;}
  else if(lane.target>=52&&lane.target<52+slots*24){slot=(lane.target-52)/24;base=52;stride=24;}
  else if(lane.target>=externalParameterTargetBase&&lane.target<externalParameterTargetBase+slots*externalParameterStride){slot=(lane.target-externalParameterTargetBase)/externalParameterStride;base=externalParameterTargetBase;stride=externalParameterStride;}
  if(slot>=0){int parameter=(lane.target-base)%stride;lane.target=base+remapInsertSlot(slot,from,to)*stride+parameter;}
 }
 return true;
}
// Targets: 0 gain, 1 pan, then 5 per insert (amount + four parameters).
inline double automationValue(const Lane& l,double t){auto& p=l.points;if(p.empty())return 0;auto it=std::upper_bound(p.begin(),p.end(),t,[](double x,const Point& y){return x<y.time;});if(it==p.begin())return it->value;if(it==p.end())return p.back().value;auto a=it-1;return a->value+(it->value-a->value)*double((t-a->time)/(it->time-a->time));}
constexpr int tempoTarget=292, meterTarget=293;
inline const Lane* tempoLane(const Track& master){for(auto& a:master.automation)if(a.target==tempoTarget&&!a.points.empty())return &a;return nullptr;}
inline double tempoAt(const Track& master,double base,double t){if(auto* a=tempoLane(master))return std::clamp(double(automationValue(*a,t)),40.,240.);return base;}
inline double quarterBeatsAt(const Track& master,double base,double time){time=std::max(0.,time);auto* lane=tempoLane(master);if(!lane)return time*base/60.;double from=0,sum=0,v=tempoAt(master,base,0);for(auto p:lane->points){if(p.time<=0)continue;double to=std::min(time,p.time);if(to>from){double next=tempoAt(master,base,to);sum+=(to-from)*(v+next)/120.;from=to;v=next;}if(from>=time)return sum;}return sum+(time-from)*v/60.;}
inline double secondsAtQuarterBeat(const Track& master,double base,double beats){if(beats<=0)return 0;if(!tempoLane(master))return beats*60/base;double lo=0,hi=beats*1.5+1;for(int i=0;i<36;i++){double mid=(lo+hi)*.5;if(quarterBeatsAt(master,base,mid)<beats)lo=mid;else hi=mid;}return (lo+hi)*.5;}
struct MeterState {int numerator=4,denominator=4; long long bar=0; double originQuarter=0;};
inline const Lane* meterLane(const Track& master){for(auto& a:master.automation)if(a.target==meterTarget&&!a.points.empty())return &a;return nullptr;}
inline MeterState meterAt(const Track& master,double base,int num,int den,double time){MeterState state{num,den,0,0};if(auto* lane=meterLane(master))for(auto p:lane->points){if(p.time>time+1e-9)break;double q=quarterBeatsAt(master,base,p.time),len=state.numerator*4./state.denominator;int id=std::clamp(int(std::round(p.value)),1,24);int nextNum=(id-1)%12+1,nextDen=id<=12?4:8;if(nextNum==state.numerator&&nextDen==state.denominator)continue;state.bar+=static_cast<long long>(std::ceil(std::max(0.,q-state.originQuarter)/len-1e-8));state.originQuarter=q;state.numerator=nextNum;state.denominator=nextDen;}return state;}
inline double clickSample(double beat,int numerator,double bpm,int denominator){double whole=std::floor(beat+1e-8),age=(beat-whole)*60/bpm*4/denominator;if(age<0||age>=.032)return 0;bool accent=static_cast<long long>(whole)%numerator==0;return (accent?.18:.11)*std::sin(6.28318530718*(accent?1500:1050)*age)*std::exp(-age*135);}
inline void applyAutomation(Track& t,double time){for(auto& l:t.automation){if(l.points.empty())continue;double v=automationValue(l,time);if(l.target==0||l.target==1)continue;else if(l.target>=externalParameterTargetBase&&l.target<externalParameterTargetBase+slots*externalParameterStride){int k=(l.target-externalParameterTargetBase)/externalParameterStride,p=(l.target-externalParameterTargetBase)%externalParameterStride;if(k>=0&&k<slots&&t.fx[size_t(k)].external)t.fx[size_t(k)].external->setParameterNormalized(p,v);}else if(l.target>=52&&l.target<52+slots*24){int k=(l.target-52)/24,b=(l.target-52)%24/3,j=(l.target-52)%3;if(t.fx[k].type==FX::EQ||t.fx[k].type==FX::Multiband){auto& a=t.fx[k].bands[b];const bool mb=t.fx[k].type==FX::Multiband;if(j==0)a.hz=std::clamp(v,20.,20000.);else if(j==1)a.gain=std::clamp(v,mb?-120.:-24.,24.);else a.q=std::clamp(v,mb?0.:.1,mb?40.:12.);}}else if(l.target>=2&&l.target<2+slots*5){int k=(l.target-2)/5,j=(l.target-2)%5;if(j==0)t.fx[k].amount=v;else t.fx[k].p[j-1]=v;}}}
inline double channelParam(const Track& t,int target,double time){for(auto& a:t.automation)if(a.target==target&&!a.points.empty())return target==0?std::clamp(automationValue(a,time),-60.,12.):std::clamp(automationValue(a,time),-1.,1.);return target==0?t.gain:t.pan;}
inline bool routingOrder(const std::vector<Track>& t,std::array<int,maxTracks>& order){if(t.size()>maxTracks)return false;std::array<int,maxTracks> degree{};auto edge=[&](int d){if(d<0||d>=int(t.size()))return;degree[d]++;};for(auto& x:t){edge(x.output);for(auto& s:x.sends)edge(s.dest);}int n=0;for(;n<int(t.size());++n){int k=0;while(k<int(t.size())&&degree[k]!=0)k++;if(k==int(t.size()))return false;order[n]=k;degree[k]=-1;auto dec=[&](int d){if(d>=0&&d<int(t.size()))--degree[d];};dec(t[k].output);for(auto& s:t[k].sends)dec(s.dest);}return true;}
inline bool route( std::vector<Track>& t,int from,int dest,bool send){if(from<0||from>=int(t.size())||dest>=int(t.size())||dest==from||dest< -1||(send&&dest<0))return false;if(dest>=0&&t[dest].kind==0)return false;auto& x=t[from];int old=x.output;if(send){if(std::any_of(x.sends.begin(),x.sends.end(),[&](auto s){return s.dest==dest;}))return false;int slot=0;for(;slot<slots;++slot)if(std::none_of(x.sends.begin(),x.sends.end(),[&](auto a){return a.slot==slot;}))break;if(slot==slots)return false;x.sends.push_back({dest,-12,slot});}else x.output=dest;std::array<int,maxTracks> order{};if(routingOrder(t,order))return true;if(send)x.sends.pop_back();else x.output=old;return false;}
inline int sendIndex(const Track& t,int slot){for(int i=0;i<int(t.sends.size());++i)if(t.sends[i].slot==slot)return i;return -1;}
inline int numberedBus(const std::vector<Track>& t,int number){for(int i=0;i<int(t.size());++i)if(t[i].kind&&t[i].busNumber==number)return i;return -1;}
inline bool assignSend(std::vector<Track>& t,int from,int slot,int dest){if(from<0||from>=int(t.size())||slot<0||slot>=slots||dest< -1||dest>=int(t.size())||dest==from||(dest>=0&&!t[dest].kind))return false;auto& a=t[from].sends;auto before=a;int k=sendIndex(t[from],slot);if(dest<0){if(k>=0)a.erase(a.begin()+k);return true;}for(auto s:a)if(s.dest==dest&&s.slot!=slot)return false;if(k>=0)a[k].dest=dest;else a.push_back({dest,-12,slot});std::array<int,maxTracks> order{};if(routingOrder(t,order))return true;a=std::move(before);return false;}
// Shared numbered destinations are created only on first use. Negative slot means channel output.
inline bool routeNumbered(std::vector<Track>& t,int from,int number,int slot){if(from<0||from>=int(t.size())||number<1||number>10||slot< -1||slot>=slots)return false;int dest=numberedBus(t,number);bool created=false;if(dest<0){if(t.size()>=maxTracks)return false;Track bus;bus.kind=2;bus.busNumber=number;bus.name="Bus "+std::to_string(number);dest=int(t.size());t.push_back(std::move(bus));created=true;}bool ok=slot<0?route(t,from,dest,false):assignSend(t,from,slot,dest);if(!ok&&created)t.pop_back();return ok;}
inline void remapRoutes(std::vector<Track>& t,int index,bool insertion){for(auto& x:t){if(insertion){if(x.output>=index)x.output++;for(auto& a:x.sends)if(a.dest>=index)a.dest++;}else{if(x.output==index)x.output=-1;else if(x.output>index)x.output--;x.sends.erase(std::remove_if(x.sends.begin(),x.sends.end(),[&](auto a){return a.dest==index;}),x.sends.end());for(auto& a:x.sends)if(a.dest>index)a.dest--;}}}
// One dry mono take at a time, with fixed-capacity capture and peak bins.
// All TakeBuffer operations are protected by Engine::mutex.
struct TakeBuffer {
 static constexpr size_t binFrames=256;
 bool active=false; int track=-1; double start=0,rate=44100; size_t count=0;
 std::vector<double> data,peaks;
 void begin(int ch,double at,double sr,size_t capacity){data.assign(capacity,0);peaks.assign((capacity+binFrames-1)/binFrames,0);track=ch;start=at;rate=sr;count=0;active=true;}
 bool full() const {return count>=data.size();}
 void append(const double* input,int n){if(!active||!input)return;for(int i=0;i<n&&count<data.size();++i){double v=std::isfinite(input[i])?input[i]:0.;data[count]=v;peaks[count/binFrames]=std::max(peaks[count/binFrames],std::abs(v));++count;}}
 Clip finish(){active=false;Clip c;c.name="Recorded Take";c.start=start;c.rate=rate;data.resize(count);c.l=std::move(data);peaks.clear();count=0;track=-1;return c;}
};
struct Scratch {std::array<std::array<double,hostBlock>,maxTracks> left{},right{};std::array<double,hostBlock> mixL{},mixR{};};

// Lock-free counters for the F9 audio callback diagnostic. The recorder is
// scoped to the double-precision render entry point, so every attempted block
// (including a block that cannot acquire the engine mutex) is accounted for.
struct AudioStats {
 std::atomic<uint64_t> blocks{0}, totalUs{0}, maxUs{0}, budgetUs{0}, overruns{0};
 void reset() noexcept {
  blocks.store(0, std::memory_order_relaxed);
  totalUs.store(0, std::memory_order_relaxed);
  maxUs.store(0, std::memory_order_relaxed);
  budgetUs.store(0, std::memory_order_relaxed);
  overruns.store(0, std::memory_order_relaxed);
 }
};
struct AudioStatsRecorder {
 AudioStats& stats;
 std::chrono::steady_clock::time_point started{std::chrono::steady_clock::now()};
 uint64_t budget;
 AudioStatsRecorder(AudioStats& s, int frames, double sampleRate) noexcept
  : stats(s), budget(static_cast<uint64_t>(std::max(1.0, std::round(
      (double(std::max(0, frames)) / std::max(1.0, sampleRate)) * 1000000.0)))) {
  stats.budgetUs.store(budget, std::memory_order_relaxed);
 }
 ~AudioStatsRecorder() noexcept {
  const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::steady_clock::now() - started).count();
  const uint64_t us = static_cast<uint64_t>(std::max<int64_t>(0, elapsed));
  stats.blocks.fetch_add(1, std::memory_order_relaxed);
  stats.totalUs.fetch_add(us, std::memory_order_relaxed);
  uint64_t previous = stats.maxUs.load(std::memory_order_relaxed);
  while (previous < us && !stats.maxUs.compare_exchange_weak(
      previous, us, std::memory_order_relaxed, std::memory_order_relaxed)) {}
  if (us > budget) stats.overruns.fetch_add(1, std::memory_order_relaxed);
 }
};

// ---- Entrada MIDI ao vivo, audicao do Rack e gravacao MIDI ------------------------------------------------------
struct LiveVoice { bool active=false; int track=-1; AudioData l,r; double rate=44100,pos=0,ratio=1,gl=1,gr=1; };
struct MidiRecEvent { double time=0; int pitch=60, velocity=0; }; // velocity 0 = nota solta
struct MidiRecorder { bool active=false; int track=-1; double startTime=0; std::vector<MidiRecEvent> events; };
inline double wallSeconds(){return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
struct Engine {
 // Soma "count" amostras de uma voz (reamostragem linear) em l/r; desativa a voz quando acaba.
 static void mixVoice(LiveVoice& v,double* l,double* r,int count,double sr){
  const size_t n=v.l.size();if(n==0){v.active=false;return;}const double* L=v.l.data();const double* R=v.r.data();const double step=v.rate*v.ratio/std::max(1.0,sr);
  for(int i=0;i<count;++i){if(v.pos>=double(n)){v.active=false;v.l=AudioData{};v.r=AudioData{};return;}const size_t q=size_t(v.pos),q2=std::min(q+1,n-1);const double fr=v.pos-double(q);l[i]+=(L[q]+fr*(L[q2]-L[q]))*v.gl;r[i]+=(R[q]+fr*(R[q2]-R[q]))*v.gr;v.pos+=step;}
 }
 std::array<LiveVoice,32> voices; size_t nextVoice=0; std::atomic<int> liveTrack{-1}; std::atomic<double> liveUntil{0}, blockStartPos{0}, blockWall{0}, lastBlockSeconds{0.01}; MidiRecorder midiRec;
 // Dispara um sample (audicao do Rack, pad MIDI, sampler). track>=0: passa pelos efeitos/volume dessa faixa; -1: vai direto ao master. Chamar com mutex travado.
 void startVoiceLocked(int track,const AudioData& l,const AudioData& r,double rate,double ratio,double gain,double pan){
  if(l.empty())return;size_t k=voices.size();for(size_t i=0;i<voices.size();++i)if(!voices[i].active){k=i;break;}if(k==voices.size()){k=nextVoice++%voices.size();}
  auto& v=voices[k];v.active=true;v.track=track;v.l=l;v.r=r.size()==l.size()?r:l;v.rate=std::max(1.0,rate);v.pos=0;v.ratio=ratio;v.gl=gain*std::min(1.0,1.0-pan);v.gr=gain*std::min(1.0,1.0+pan);
 }
 void startVoice(int track,const AudioData& l,const AudioData& r,double rate,double ratio,double gain,double pan){std::lock_guard lock(mutex);startVoiceLocked(track,l,r,rate,ratio,gain,pan);}
 // Canal do Rack tocado a partir da interface (clicar no nome do canal): audicao direta no master.
 void previewChannel(const InstrumentChannel& ch,int velocity=100){startVoice(-1,ch.sampleL,ch.sampleR,ch.sampleRate,1.0,db(ch.gain)*double(std::clamp(velocity,1,127))/127.0,ch.pan);}
 // Instante da transporte (s) estimado para um evento que chega agora: posicao no inicio do ultimo bloco + tempo real decorrido (limitado a 2 blocos).
 double liveTransportTime() const {const double wall=wallSeconds()-blockWall.load();return blockStartPos.load()+std::clamp(wall,0.0,lastBlockSeconds.load()*2.0);}
 // Nota MIDI ao vivo (teclado MIDI, teclado do computador). Grava se houver gravacao MIDI e toca na faixa "ao vivo" (liveTrack).
 void liveMidi(int pitch,int velocity,bool on){
  if(pitch<0||pitch>127)return;std::lock_guard lock(mutex);
  if(midiRec.active&&playing.load()&&midiRec.events.size()<midiRec.events.capacity())midiRec.events.push_back({liveTransportTime(),pitch,on?std::clamp(velocity,1,127):0});
  liveUntil=wallSeconds()+3.0;
  const int k=liveTrack.load();
  auto channelFor=[&](const MidiPattern& pat)->const InstrumentChannel*{for(size_t q=0;q<pat.channels.size();++q)if(pat.channels[q].pitchFor(q)==pitch&&!pat.channels[q].mute&&!pat.channels[q].sampleL.empty())return &pat.channels[q];return nullptr;};
  if(k>=0&&k<int(tracks.size())){
   auto& t=tracks[size_t(k)];
   if(t.samplerTrack){if(on&&t.samplerLoaded&&!t.samplerSample.l.empty())startVoiceLocked(k,t.samplerSample.l,t.samplerSample.r,t.samplerSample.rate,std::pow(2.0,(double(pitch)-double(t.samplerRoot))/12.0),std::clamp(t.samplerGain,0.0,2.0)*double(velocity)/127.0,0.0);}
   else if(t.instrument){t.instrument->liveNote(pitch,on?velocity:0,on);}
   else if(on){int pi=-1;for(const auto& c:t.clips)if(c.midiClip&&c.midiPatternIndex>=0&&c.midiPatternIndex<int(midiPatterns.size())){pi=c.midiPatternIndex;break;}
    if(pi<0&&!midiPatterns.empty())pi=std::clamp(activeMidiPattern.load(),0,int(midiPatterns.size())-1);
    if(pi>=0)if(auto* ch=channelFor(midiPatterns[size_t(pi)]))startVoiceLocked(k,ch->sampleL,ch->sampleR,ch->sampleRate,1.0,db(ch->gain)*double(velocity)/127.0,ch->pan);}
  } else if(on&&!midiPatterns.empty()){ // sem faixa MIDI selecionada: toca o canal do padrao aberto no Rack (audicao)
   if(auto* ch=channelFor(midiPatterns[size_t(std::clamp(activeMidiPattern.load(),0,int(midiPatterns.size())-1))]))startVoiceLocked(-1,ch->sampleL,ch->sampleR,ch->sampleRate,1.0,db(ch->gain)*double(velocity)/127.0,ch->pan);
  }
 }
 void beginMidiRecord(int track,double startTime){std::lock_guard lock(mutex);midiRec.active=true;midiRec.track=track;midiRec.startTime=startTime;midiRec.events.clear();midiRec.events.reserve(50000);}
 // Encerra e devolve os eventos gravados (tempos em segundos da transporte).
 std::vector<MidiRecEvent> endMidiRecord(int& track,double& startTime){std::lock_guard lock(mutex);track=midiRec.track;startTime=midiRec.startTime;midiRec.active=false;auto out=std::move(midiRec.events);midiRec.events={};return out;}
 // Converte eventos on/off em notas relativas ao inicio do clipe (em beats). "shiftSeconds" compensa latencia (positivo = mais cedo).
 std::vector<MidiNote> recordedNotes(const std::vector<MidiRecEvent>& events,double clipStartSeconds,double endSeconds,double shiftSeconds) const {
  std::vector<MidiNote> out;const double base=std::clamp(tempo.load(),40.0,240.0);const double clipBeat=quarterBeatsAt(master,base,clipStartSeconds);
  struct Open{double start;int vel;};std::array<std::vector<Open>,128> open;
  auto beatOf=[&](double t){return std::max(0.0,quarterBeatsAt(master,base,std::max(clipStartSeconds,t-shiftSeconds))-clipBeat);};
  auto close=[&](int pitch,double t){auto& v=open[size_t(pitch)];if(v.empty())return;Open o=v.front();v.erase(v.begin());MidiNote n;n.pitch=pitch;n.velocity=uint8_t(o.vel);n.startBeat=beatOf(o.start);n.lengthBeats=std::max(1.0/16.0,beatOf(t)-n.startBeat);out.push_back(n);};
  for(const auto& ev:events){if(ev.pitch<0||ev.pitch>127)continue;if(ev.velocity>0)open[size_t(ev.pitch)].push_back({ev.time,ev.velocity});else close(ev.pitch,ev.time);}
  for(int p=0;p<128;++p)while(!open[size_t(p)].empty())close(p,endSeconds);
  std::stable_sort(out.begin(),out.end(),[](const MidiNote& a,const MidiNote& b){return a.startBeat<b.startBeat;});return out;
 }
 std::unique_ptr<Scratch> scratch=std::make_unique<Scratch>(); AudioStats stats; std::atomic<uint64_t> missedBlocks{0};
 std::mutex mutex; TakeBuffer take; int monitorTrack=-1; std::vector<MidiPattern> midiPatterns; std::atomic<int> activeMidiPattern{0}; Clip samplerSample; bool samplerLoaded=false; double samplerGain=0.8; int samplerRoot=60; std::atomic<uint64_t> missedInputFrames{0}; std::vector<Track> tracks; Track master{"Master"};
 std::array<std::atomic<double>,maxTracks> meters{}; std::atomic<double> masterMeter{0},masterL{0},masterR{0},lufs{-120}; std::array<std::atomic<double>,maxTracks> meterL{},meterR{}; Band loudShelf,loudHP; double loudSum=0, loudBlock=0; uint64_t loudCount=0, loudBlocks=0; int loudN=0;
 std::atomic<bool> playing{false}, metronome{false}; std::atomic<double> metronomeGain{0.8}; std::atomic<double> tempo{120}; std::atomic<int> numerator{4},denominator{4}; std::atomic<double> position{0}, anchor{0}, rate{44100}; std::atomic<bool> loopEnabled{false}; std::atomic<double> loopStart{0},loopEnd{4};
 void setLoop(double a,double b,bool enabled){a=std::max(0.0,a);b=std::max(a+0.05,b);loopStart=a;loopEnd=b;loopEnabled=enabled;}
 // Latencia total (amostras) que o PDC aplica ao conjunto: a exportacao descarta esse atraso inicial e renderiza o fim.
 int pdcLatencySamples() const {int m=0;for(auto& t:tracks){int s=0;for(auto& f:t.fx)s+=insertLatency(f);m=std::max(m,s);}return m;}
 void seek(double s){std::lock_guard lock(mutex); anchor=position=std::max(0.,s); returnTo=anchor.load();}
 void resetInstruments(){for(auto& t:tracks)if(t.instrument)t.instrument->reset();}
 // Play/Stop: parar volta o cursor para onde o usuario clicou/comecou (returnTo). Pausa fica em pauseToggle().
 std::atomic<double> returnTo{0};
 void toggle(){
  std::lock_guard lock(mutex);
  if(playing){playing=false;anchor=position=returnTo.load();resetInstruments();}
  else {
   if(loopEnabled.load()&&(anchor.load()<loopStart.load()||anchor.load()>=loopEnd.load()))anchor=loopStart.load();
   returnTo=anchor.load();position=anchor.load();playing=true;
  }
 }
 void pauseToggle(){
  std::lock_guard lock(mutex);
  if(playing){
   // Pause must freeze at the current transport position. Keeping the old
   // start anchor here made every pause jump back to the beginning of playback.
   const double pausedAt=position.load();
   // Pausing is a transport operation, not a DSP reset. Keep instrument voices
   // and effect delay lines intact so resuming does not restart their state.
   playing=false;anchor=pausedAt;position=pausedAt;
  }else {
   if(loopEnabled.load()&&(anchor.load()<loopStart.load()||anchor.load()>=loopEnd.load()))anchor=loopStart.load();
   position=anchor.load();playing=true;
  }
 }
 void stop(){std::lock_guard lock(mutex);playing=false;anchor=position=returnTo.load();resetInstruments();}
 // Copy only the data needed by the MIDI editor while holding the shared engine
 // mutex. The caller can then paint the complete piano roll without blocking the
 // real-time audio callback for an entire GUI frame.
 bool copyMidiPattern(int index,MidiPattern& destination,double& playhead) {
  std::lock_guard lock(mutex);
  if(midiPatterns.empty())return false;
  index=std::clamp(index,0,int(midiPatterns.size()-1));
  destination=midiPatterns[size_t(index)];
  const double total=double(destination.lengthSteps)/double(std::max(1,destination.stepsPerBeat));
  // A Piano Roll is a local view of its MIDI clip, not the global song clock.
  // Anchor the ruler/playhead to the first arrangement clip that references this pattern.
  double clipStart=0.0;
  bool foundClip=false;
  for(const auto& track:tracks)for(const auto& clip:track.clips)
   if(clip.midiClip&&clip.midiPatternIndex==index&&(!foundClip||clip.start<clipStart)){
    clipStart=clip.start;foundClip=true;
   }
  const double songBeat=quarterBeatsAt(master,tempo.load(),position.load());
  const double clipBeat=quarterBeatsAt(master,tempo.load(),clipStart);
  const double localBeat=std::max(0.0,songBeat-clipBeat);
  playhead=total>0.0?std::fmod(localBeat,total):0.0;
  return true;
 }
 void resetFx(){loudSum=loudBlock=0;loudCount=loudBlocks=0;loudN=0;lufs=-120;loudShelf=Band{};loudShelf.hz=1681.97;loudShelf.gain=4;loudShelf.q=.707;loudShelf.type=2;coefficients(loudShelf,rate);loudHP=Band{};loudHP.hz=38.135;loudHP.q=.5003;loudHP.type=3;coefficients(loudHP,rate);auto clear=[](Track& t){for(auto& f:t.fx){if(f.external)f.external->reset();f.mbEnv.fill(0);f.mbGR.fill(0);f.mbLow={};f.pitchRatio=f.pitchTarget=1;f.pitchHz=0;f.pitchPhase=.25;f.pitchConfidence=0;f.pitchMix=0;f.pitchCount=f.pitchHold=0;f.env=f.gr=f.lowL=f.lowR=f.phase=f.heldL=f.heldR=0;f.cursor=0;f.revL.fill(0);f.revR.fill(0);std::fill(f.spectrum.begin(),f.spectrum.end(),0);f.spectrumPos=0;std::fill(f.dl.begin(),f.dl.end(),0);std::fill(f.dr.begin(),f.dr.end(),0);for(auto& b:f.bands){b.z1[0]=b.z1[1]=b.z2[0]=b.z2[1]=0;}for(auto& x:f.mbX){x.z1[0]=x.z1[1]=x.z2[0]=x.z2[1]=0;}for(auto& x:f.mbPostEq){x.z1[0]=x.z1[1]=x.z2[0]=x.z2[1]=0;}}};for(auto& t:tracks){clear(t);if(t.instrument)t.instrument->reset();}clear(master);}
 // R11: effectBlock() processa um bloco inteiro de um insert, com as constantes
 // (db/pow/exp dos parametros) calculadas UMA vez por bloco em vez de por amostra.
 // A matematica por amostra e identica a effect() antiga; effect() por amostra
 // virou um wrapper (count=1) para o teste fx_individual e o overload float.
 static void effectBlock(Insert& f,double* l,double* r,int count,double sr){if(f.bypass||f.type==FX::Empty||count<=0)return;switch(f.type){case FX::Empty:break;
 case FX::SoftClipper:{double g=db(std::clamp(f.amount,0.,24.)),c=db(std::clamp(f.p[0],-18.,0.)),soft=std::clamp(f.p[1]/100,.05,1.);auto clip=[&](double x){x=x*g/c;return c*std::clamp((1-soft)*x+soft*std::tanh(x),-1.,1.);};for(int j=0;j<count;++j){l[j]=clip(l[j]);r[j]=clip(r[j]);}break;}
 case FX::Saturation:{double g=db(std::clamp(f.amount,0.,24.)),den=std::max(1.,g*.65);for(int j=0;j<count;++j){l[j]=std::tanh(l[j]*g)/den;r[j]=std::tanh(r[j]*g)/den;}break;}
 case FX::Limiter:{double g=db(std::clamp(f.amount,0.,24.)),c=db(std::clamp(f.p[0],-18.,0.)),rel=std::exp(-1./double(sr*.001*std::max(5.,f.p[1]>0?f.p[1]:80)));for(int j=0;j<count;++j){double peak=std::max(std::abs(l[j]),std::abs(r[j]));double target=peak*g>c?1-c/std::max(peak*g,1e-8):0;f.env=std::max(target,f.env*rel);double out=g*(1-f.env);l[j]=std::clamp(l[j]*out,-c,c);r[j]=std::clamp(r[j]*out,-c,c);}f.gr=20*std::log10(std::max(1e-8,1-f.env));break;}
 case FX::Compressor:case FX::OptoCompressor:case FX::FETCompressor:case FX::VCACompressor:{double aA=std::exp(-1./double(sr*.001*std::max(1.,f.p[1]>0?f.p[1]:10))),aR=std::exp(-1./double(sr*.001*std::max(1.,f.p[2]>0?f.p[2]:120))),knee=f.type==FX::OptoCompressor?12.:f.type==FX::VCACompressor?6.:0.,ratio=1-1/std::max(1.,f.p[0]>0?f.p[0]:4);for(int j=0;j<count;++j){double peak=std::max(std::abs(l[j]),std::abs(r[j]));double det=f.type==FX::OptoCompressor?peak*peak:peak;double a=det>f.env?aA:aR;f.env=a*f.env+(1-a)*det;double level=f.type==FX::OptoCompressor?std::sqrt(std::max(0.,f.env)):f.env;double over=20*std::log10(std::max(level,1e-8))-f.amount;double v=std::max(0.,over);if(knee>0&&over>-knee*.5&&over<knee*.5)v=(over+knee*.5)*(over+knee*.5)/(2*knee);f.gr=-ratio*v;double g=db(f.gr+f.p[3]);l[j]*=g;r[j]*=g;if(f.type==FX::FETCompressor){l[j]=std::tanh(l[j]*1.08)/1.08;r[j]=std::tanh(r[j]*1.08)/1.08;}}break;}
 case FX::EQ:{if(!f.spectrum.empty())f.spectrumRate=sr;for(int j=0;j<count;++j){if(!f.spectrum.empty())f.spectrum[f.spectrumPos++%f.spectrum.size()]=(l[j]+r[j])*.5;for(int i=0;i<8;i++)if(f.soloBand<0||f.soloBand==i){l[j]=filter(f.bands[i],l[j],0);r[j]=filter(f.bands[i],r[j],1);}}break;}
 case FX::Gate:{double th=db(f.amount),aA=std::exp(-1./double(sr*.001*std::max(1.,f.p[1]))),aR=std::exp(-1./double(sr*.001*std::max(1.,f.p[0])));for(int j=0;j<count;++j){double peak=std::max(std::abs(l[j]),std::abs(r[j]));double target=peak>=th?1.:0.;double a=target>f.env?aA:aR;f.env=a*f.env+(1-a)*target;l[j]*=f.env;r[j]*=f.env;}break;}
 case FX::DeEsser:{double a=1-std::exp(-6.2831853*std::min(f.amount,double(sr*.45))/double(sr)),th=db(f.p[0]),red=f.p[1]/100;for(int j=0;j<count;++j){f.lowL+=a*(l[j]-f.lowL);f.lowR+=a*(r[j]-f.lowR);double hl=l[j]-f.lowL,hr=r[j]-f.lowR;double over=std::max(std::abs(hl),std::abs(hr));double target=over>th?1-red:1;f.env=.99*f.env+.01*target;l[j]=f.lowL+hl*f.env;r[j]=f.lowR+hr*f.env;}break;}
 case FX::StereoWidth:{double w=std::clamp(f.amount/100,0.,2.);for(int j=0;j<count;++j){double mid=(l[j]+r[j])*.5,side=(l[j]-r[j])*.5*w;l[j]=mid+side;r[j]=mid-side;}break;}
 case FX::Tremolo:case FX::AutoPan:{double depth=std::clamp(f.p[0]/100,0.,1.),step=double(6.28318530718*std::clamp(f.amount,.05,20.)/sr),wet=std::clamp(f.p[1]/100,0.,1.);for(int j=0;j<count;++j){double v=std::sin(f.phase);f.phase+=step;if(f.phase>=6.2831853)f.phase-=6.2831853;if(f.type==FX::Tremolo){double g=1-wet*depth*(.5+.5*v);l[j]*=g;r[j]*=g;}else{l[j]*=1-depth*std::max(0.,v);r[j]*=1-depth*std::max(0.,-v);}}break;}
 case FX::Bitcrusher:{int hold=std::clamp(int(f.p[0]),1,32);double scale=std::pow(2.,std::clamp(f.amount,4.,16.)-1),m=std::clamp(f.p[1]/100,0.,1.);for(int j=0;j<count;++j){if(f.cursor++%size_t(hold)==0){f.heldL=std::round(l[j]*scale)/scale;f.heldR=std::round(r[j]*scale)/scale;}l[j]+=(f.heldL-l[j])*m;r[j]+=(f.heldR-r[j])*m;}break;}
 case FX::Cassette:case FX::BassEnhancer:case FX::VocalEnhancer:case FX::TiltEQ:{double hz=f.type==FX::Cassette?f.p[0]:f.amount;double a=1-std::exp(-6.2831853*std::clamp(hz,20.,double(sr*.45))/double(sr));if(f.type==FX::Cassette){double drive=db(std::clamp(f.amount,0.,18.)),mix=std::clamp(f.p[2]/100,0.,1.),d=std::clamp(f.p[1]/100,0.,1.),den=std::max(1.,drive*.65);auto wet=[&](double x,double low){return std::tanh(drive*(low*(1-d)+x*d))/den;};for(int j=0;j<count;++j){f.lowL+=a*(l[j]-f.lowL);f.lowR+=a*(r[j]-f.lowR);l[j]+=(wet(l[j],f.lowL)-l[j])*mix;r[j]+=(wet(r[j],f.lowR)-r[j])*mix;}}else if(f.type==FX::BassEnhancer){double g=db(f.p[0])-1;for(int j=0;j<count;++j){f.lowL+=a*(l[j]-f.lowL);f.lowR+=a*(r[j]-f.lowR);l[j]+=f.lowL*g;r[j]+=f.lowR*g;}}else if(f.type==FX::VocalEnhancer){double g=db(f.p[0])-1,m=std::clamp(f.p[1]/100,0.,1.);for(int j=0;j<count;++j){f.lowL+=a*(l[j]-f.lowL);f.lowR+=a*(r[j]-f.lowR);l[j]+=(l[j]-f.lowL)*g*m;r[j]+=(r[j]-f.lowR)*g*m;}}else{double low=db(-f.p[0]*.5),high=db(f.p[0]*.5);for(int j=0;j<count;++j){f.lowL+=a*(l[j]-f.lowL);f.lowR+=a*(r[j]-f.lowR);l[j]=f.lowL*low+(l[j]-f.lowL)*high;r[j]=f.lowR*low+(r[j]-f.lowR)*high;}}break;}
 case FX::Reverb:case FX::PlateReverb:case FX::HallReverb:{if(f.dl.size()<16||f.dr.size()<16)break;size_t seg=f.dl.size()/4;double m=std::clamp(f.p[1]/100,0.,1.);for(int j=0;j<count;++j){size_t at=f.cursor%seg;double wetL=0,wetR=0;double inL=l[j],inR=r[j];for(int k=0;k<4;k++){size_t offset=size_t(k)*seg;size_t dL=std::clamp(f.revDelayL[k],size_t(1),seg-1),dR=std::clamp(f.revDelayR[k],size_t(1),seg-1);double a=f.dl[offset+(at+seg-dL)%seg],b=f.dr[offset+(at+seg-dR)%seg];f.revL[k]+=(1-f.revDamp)*(a-f.revL[k]);f.revR[k]+=(1-f.revDamp)*(b-f.revR[k]);f.dl[offset+at]=inL*.85+inR*.15+f.revL[k]*f.revFbL[k];f.dr[offset+at]=inR*.85+inL*.15+f.revR[k]*f.revFbR[k];wetL+=a;wetR+=b;}f.cursor=(at+1)%seg;l[j]=inL*(1-m)+wetL*.25*m;r[j]=inR*(1-m)+wetR*.25*m;}break;}
 case FX::Multiband:{ // Ash Multiband (R18): banco Linkwitz-Riley 4a ordem + lei de ganho LIMITADA (R12) + detector de PICO. Zero latencia, deterministico.
 /* R18: reversao da lei nao limitada (R13) e do detector RMS por janela (R17).
 A lei limitada GR = comp*min(over/head, 1) (GR maxima = comp amount, linear em
 dB entre o threshold e thr+headroom) foi a mais proxima do AU na vocal REAL
 (0.3.24: erro total de GR 12,2 dB; as versoes nao limitadas: 18,8/19,1/26,5 dB).
 O detector de pico (attack/release dos knobs, 1x) e o unico validado na vocal
 real: a ancora 0.3.24 reproduziu os niveis de saida medidos a ~1 dB. O detector
 por janela do R17 foi removido — na reconstrucao ele parecia bom, mas o
 cross-check 0.3.29 provou que a reconstrucao superestima o GR do detector
 por janela em ~5-10 dB na vocal real (a janela e diluida pelos gaps da vocal
 esparsa). O piso de threshold -53 dB (ashMbEffThr) tambem foi removido: piora
 B1 em +1,15 dB e nao ajuda nada. Os comps por banda sao a calibracao R18
 (WILL: 12,8/21,6/14,2/11,5 dB — ver ashMbWill); o knob Comp Amount por banda
 vai de 0..30 dB (estendido no R19; o B2 = 27,2 dB do R20 cabe). Sem piso, sem janela, sem RMS: pico + lei limitada. */
 double fc[3];{double prev=80.;for(int b=0;b<3;b++){fc[b]=std::clamp(f.bands[b].hz,prev+10.,double(sr*.4)-(2-b)*10.);prev=fc[b];}}
 const double preG=db(f.p[2]),postG=db(f.p[3]);
 const double cA=std::exp(-1./double(sr*.001*std::max(1.,f.p[0]))),cR=std::exp(-1./double(sr*.001*std::max(1.,f.p[1])));
 const double thr[4]={f.bands[0].gain,f.bands[1].gain,f.bands[2].gain,f.bands[3].gain};
 const double head[4]={std::max(0.,f.bands[0].q),std::max(0.,f.bands[1].q),std::max(0.,f.bands[2].q),std::max(0.,f.bands[3].q)};
 const double comp[4]={f.mbComp[0],f.mbComp[1],f.mbComp[2],f.mbComp[3]};
 const double eqG[4]={db(f.mbEq[0]),db(f.mbEq[1]),db(f.mbEq[2]),db(f.mbEq[3])};
 for(int c=0;c<3;c++)for(int k=0;k<4;k++){auto& x=f.mbX[c*4+k];x.hz=fc[c];coefficients(x,sr,(k%4<2)?4:3);} // type 4=LP, 3=HP (RBJ)
 for(int k=0;k<6;k++)coefficients(f.mbPostEq[k],sr,0); // R25: post-EQ (type 0 = peaking; ver ashMbPostEq)
 for(int j=0;j<count;++j){
  double rem[2]={preG*l[j],preG*r[j]};double bnd[4][2]{};
  for(int c=0;c<3;c++){
   for(int ch=0;ch<2;ch++){double v=rem[ch];v=filter(f.mbX[c*4+0],v,ch);v=filter(f.mbX[c*4+1],v,ch);bnd[c][ch]=v;}
   for(int ch=0;ch<2;ch++){rem[ch]=filter(f.mbX[c*4+2],rem[ch],ch);rem[ch]=filter(f.mbX[c*4+3],rem[ch],ch);}
  }
  bnd[3][0]=rem[0];bnd[3][1]=rem[1];
  l[j]=r[j]=0;double grMin=0;
  for(int b=0;b<4;b++){
   double pk=std::max(std::abs(bnd[b][0]),std::abs(bnd[b][1])); // deteccao ligada: max(L,R)
   double a=pk>f.mbEnv[b]?cA:cR;f.mbEnv[b]=a*f.mbEnv[b]+(1-a)*pk;
   double over=std::max(0.,20*std::log10(std::max(f.mbEnv[b],1e-8))-thr[b]);
   double fr=head[b]<=0?1.:std::min(1.,over/head[b]); // 0 abaixo do threshold, 1 acima de thr+headroom, linear em dB entre eles
   f.mbGR[b]=-comp[b]*fr;
   double g=eqG[b]*db(f.mbGR[b]);
   l[j]+=g*bnd[b][0];r[j]+=g*bnd[b][1];
   grMin=std::min(grMin,f.mbGR[b]);
  }
  for(int k=0;k<6;k++){l[j]=filter(f.mbPostEq[k],l[j],0);r[j]=filter(f.mbPostEq[k],r[j],1);} // R25: correcao cirurgica (post-EQ) — ver ashMbPostEq
  l[j]*=postG;r[j]*=postG;f.gr=grMin;
 }break;}
 case FX::PitchShift:{
  if(f.dl.size()<4096||f.dr.size()!=f.dl.size())break;
  const size_t cap=f.dl.size();
  const double semis=std::clamp(f.amount,-12.0,12.0);
  if(std::abs(semis)<0.01)break;
  const double ratio=std::pow(2.0,semis/12.0);
  const double range=std::clamp(sr*.05,2048.0,double(cap/2-2));
  const double mix=std::clamp(f.p[0]/100.0,0.0,1.0);
  for(int j=0;j<count;++j){
   const size_t write=f.cursor%cap;
   f.dl[write]=l[j]; f.dr[write]=r[j];
   auto readHead=[&](const std::vector<double>& buf,double ph){
    ph-=std::floor(ph); double delay=32.0+ph*range;
    double x=double(write)+double(cap)-delay; x-=std::floor(x/double(cap))*double(cap);
    size_t a=size_t(x),b=(a+1)%cap;double frac=x-double(a);
    return buf[a]+(buf[b]-buf[a])*frac;
   };
   double phA=f.phase,phB=phA+.5;phB-=std::floor(phB);
   double w=.5-.5*std::cos(6.28318530718*phA);
   double wetL=w*readHead(f.dl,phA)+(1-w)*readHead(f.dl,phB);
   double wetR=w*readHead(f.dr,phA)+(1-w)*readHead(f.dr,phB);
   f.phase+=(1.0-ratio)/range;f.phase-=std::floor(f.phase);
   f.cursor=(write+1)%cap;
   l[j]+=(wetL-l[j])*mix;r[j]+=(wetR-r[j])*mix;
  }
  break;
 }
 case FX::PitchCorrection:{
  const double rate=std::clamp(sr,8000.0,384000.0);
  if(!f.tune.dsp||f.tune.dsp->sampleRate()!=rate){f.tune.dsp=std::make_unique<AshTune45>();f.tune.dsp->prepare(rate);f.tune.dsp->setPhase(f.tune.phase);}
  AshTune45::Params prm;
  prm.amount=std::clamp(f.amount/100.,0.,1.);
  prm.responseMs=std::clamp(f.p[0],1.,250.);
  prm.root=std::clamp(int(std::lround(f.p[1])),0,11);
  prm.scale=std::clamp(int(std::lround(f.p[2])),0,2);
  prm.humanizeCents=std::clamp(f.p[3],0.,100.)*.25;
  prm.voice=std::clamp(int(std::lround(f.bands[0].gain)),0,7);
  f.tune.dsp->setParams(prm);
  for(int j=0;j<count;++j)f.tune.dsp->process(l[j],r[j]);
  f.pitchHz=f.tune.dsp->pitchHz();f.pitchRatio=f.tune.dsp->pitchRatio();
  break;
 }
 case FX::TubeDrive:{double drive=db(std::clamp(f.amount,0.,24.)),mix=std::clamp(f.p[0]/100,0.,1.),den=std::max(1.,drive*.55);auto tube=[&](double x){double y=x*drive;return (std::tanh(y+.18)-std::tanh(.18))/den;};for(int j=0;j<count;++j){l[j]+=(tube(l[j])-l[j])*mix;r[j]+=(tube(r[j])-r[j])*mix;}break;}
 case FX::ConsoleEQ:{double a=1-std::exp(-6.2831853*180/double(sr)),b=1-std::exp(-6.2831853*4200/double(sr)),gL=db(f.amount),gM=db(f.p[0]),gH=db(f.p[1]);for(int j=0;j<count;++j){auto& lowL=f.mbLow[0][0];auto& highL=f.mbLow[1][0];lowL+=a*(l[j]-lowL);highL+=b*(l[j]-highL);l[j]=lowL*gL+(highL-lowL)*gM+(l[j]-highL)*gH;auto& lowR=f.mbLow[0][1];auto& highR=f.mbLow[1][1];lowR+=a*(r[j]-lowR);highR+=b*(r[j]-highR);r[j]=lowR*gL+(highR-lowR)*gM+(r[j]-highR)*gH;}break;}
 case FX::PingPong:case FX::TapeDelay:case FX::Flanger:{if(f.dl.empty())break;size_t n=f.dl.size();double fbBase=std::clamp(f.p[0]/100,0.,.85),mix=std::clamp(f.p[1]/100,0.,1.),z=1-std::exp(-6.2831853*3500/double(sr)),phStepF=double(6.2831853*f.amount/sr),phStepT=double(6.2831853*.6/sr);for(int j=0;j<count;++j){double ms=f.amount,fb=fbBase;if(f.type==FX::Flanger){ms=4+std::clamp(f.p[0],1.,3.8)*std::sin(f.phase);fb=.35;f.phase+=phStepF;}if(f.type==FX::TapeDelay){ms+=1.2*std::sin(f.phase);f.phase+=phStepT;}if(f.phase>6.2831853)f.phase-=6.2831853;double d=std::clamp(double(ms*sr*.001),1.,double(n-2));size_t k=size_t(d);double u=d-k;auto tap=[&](const auto& v){return v[(f.cursor+n-k)%n]*(1-u)+v[(f.cursor+n-k-1)%n]*u;};double a=tap(f.dl),b=tap(f.dr),al=a,br=b;if(f.type==FX::TapeDelay){f.lowL+=z*(a-f.lowL);f.lowR+=z*(b-f.lowR);al=std::tanh(f.lowL*1.2);br=std::tanh(f.lowR*1.2);}f.dl[f.cursor]=l[j]+(f.type==FX::PingPong?br:al)*fb;f.dr[f.cursor]=r[j]+(f.type==FX::PingPong?al:br)*fb;f.cursor=(f.cursor+1)%n;l[j]+=(a-l[j])*mix;r[j]+=(b-r[j])*mix;}break;}
 case FX::Echo:case FX::Chorus:{if(f.dl.empty())break;size_t n=f.dl.size();double feedback=std::clamp(f.p[0]/100,0.,.9),mix=std::clamp(f.p[1]/100,0.,1.),phStep=double(6.2831853*f.amount/sr);for(int j=0;j<count;++j){double delay=f.amount*.001,fb=feedback;if(f.type==FX::Chorus){delay=.015+f.p[0]*.001*std::sin(f.phase);fb=0;f.phase+=phStep;if(f.phase>6.2831853)f.phase-=6.2831853;}size_t d=std::clamp(size_t(std::max(1.,delay*sr)),size_t(1),n-1),d2=f.type==FX::Echo?d:std::min(n-1,d+d/7+1);double a=f.dl[(f.cursor+n-d)%n],b=f.dr[(f.cursor+n-d2)%n];f.dl[f.cursor]=l[j]+a*fb;f.dr[f.cursor]=r[j]+b*fb;f.cursor=(f.cursor+1)%n;l[j]=l[j]*(1-mix)+a*mix;r[j]=r[j]*(1-mix)+b*mix;}break;}
 }}
 static void effect(Insert& f,double& l,double& r,double sr){effectBlock(f,&l,&r,1,sr);}
 static void effect(Insert& f,float& l,float& r,double sr){double dl=l,dr=r;effect(f,dl,dr,sr);l=float(dl);r=float(dr);}
 // Versao em bloco de sample(): mesmos calculos, mas com ponteiros/tamanho levados para fora do laco por amostra.
 static void blockSample(const Clip& c,double at,int count,double sr,double* l,double* r){
  if(!(c.rate>0))return;const size_t n=c.l.size();if(n==0)return;const double* L=c.l.data();const double* R=c.r.size()==n?c.r.data():L;
  const double dn=double(n),rate=c.rate,start=c.start;
  for(int i=0;i<count;++i){const double x=(at+i/sr-start)*rate;if(x<0||x>=dn)continue;const size_t k=size_t(x),j=std::min(k+1,n-1);const double a=double(x-double(k));
   l[i]+=L[k]+a*(L[j]-L[k]);r[i]+=R[k]+a*(R[j]-R[k]);}
 }
 static void sample(const Clip& c,double t,double& l,double& r){if(!(c.rate>0))return;double x=(t-c.start)*c.rate;if(x<0||x>=double(c.l.size()))return;size_t k=size_t(x), j=std::min(k+1,c.l.size()-1);double a=double(x-k);l+=c.l[k]+a*(c.l[j]-c.l[k]);const auto& b=c.r.size()==c.l.size()?c.r:c.l;r+=b[k]+a*(b[j]-b[k]);}
 // No memory allocation, file I/O or blocking lock on the audio callback.
 void render(double* outL,double* outR,int n,const double* input=nullptr){DenormalGuard denormalGuard;blockStartPos=position.load();blockWall=wallSeconds();lastBlockSeconds=double(n)/std::max(1.0,rate.load());AudioStatsRecorder statsRecorder(stats,n,rate.load(std::memory_order_relaxed));std::fill_n(outL,n,0.);if(outR)std::fill_n(outR,n,0.);std::unique_lock lock(mutex,std::try_to_lock);if(!lock.owns_lock()){/* Round 6: a espera antiga de 250 us perdia um bloco inteiro (~10 ms de silencio) sempre que a UI segurava o mutex um pouco mais — p.ex. sync() atualizando 10 linhas de insert sob o lock — o que afina sons sustentados como o 808 ao vivo, enquanto o export offline (sem disputa) soa cheio. Esperar ate 1 ms (ou 1/4 do orcamento do bloco) ainda cabe no orcamento do callback e cobre esses holds curtos; se o lock nao vier, o comportamento e o mesmo de antes (bloco silencioso + missedBlocks++). */const double blockUs=double(n)/std::max(1.0,rate.load(std::memory_order_relaxed))*1e6;const auto until=std::chrono::steady_clock::now()+std::chrono::microseconds(long(std::min(1000.0,blockUs*0.25)));while(!lock.owns_lock()&&std::chrono::steady_clock::now()<until){cpuRelax();if(lock.try_lock())break;}}if(!lock.owns_lock()){missedBlocks.fetch_add(1,std::memory_order_relaxed);if(input)missedInputFrames.fetch_add(n,std::memory_order_relaxed);return;}bool running=playing.load();bool looping=running&&loopEnabled.load()&&loopEnd.load()>loopStart.load()+0.05;bool monitoring=input&&monitorTrack>=0&&monitorTrack<int(tracks.size())&&tracks[monitorTrack].kind==0;if(take.active&&input&&running)take.append(input,n);bool liveSound=wallSeconds()<liveUntil.load();if(!liveSound)for(const auto& v:voices)if(v.active){liveSound=true;break;}
 if(!running&&!monitoring&&!liveSound){for(auto& m:meters)m=0;for(auto& m:meterL)m=0;for(auto& m:meterR)m=0;masterMeter=masterL=masterR=0;return;}double sr=rate.load(),pos=position.load();bool anySolo=false;double end=0;std::array<int,maxTracks> order{};if(!routingOrder(tracks,order))return;std::array<bool,maxTracks> audible{};for(size_t k=0;k<tracks.size();++k){auto& t=tracks[k];anySolo|=t.solo;audible[k]=t.solo;for(auto& c:t.clips){end=std::max(end,c.start+c.duration());if(running&&c.midiClip&&c.midiPatternIndex>=0&&c.midiPatternIndex<int(midiPatterns.size()))end=std::max(end,midiClipTailEnd(t,midiPatterns[size_t(c.midiPatternIndex)],c,std::clamp(tempo.load(),40.0,240.0)));}}if(anySolo){std::array<bool,maxTracks> upstream=audible;for(int pass=0;pass<int(tracks.size());++pass)for(size_t k=0;k<tracks.size();++k){auto& t=tracks[k];if(t.output>=0&&t.output<int(tracks.size())&&upstream[t.output])upstream[k]=true;for(auto& x:t.sends)if(x.dest>=0&&x.dest<int(tracks.size())&&upstream[x.dest])upstream[k]=true;}audible=upstream;for(int pass=0;pass<int(tracks.size());++pass)for(size_t k=0;k<tracks.size();++k){auto& t=tracks[k];if(t.output>=0&&t.output<int(tracks.size())&&audible[k])audible[t.output]=true;for(auto& x:t.sends)if(x.dest>=0&&x.dest<int(tracks.size())&&audible[k])audible[x.dest]=true;}}else audible.fill(true);
if(take.active||(!running&&monitoring))end=std::max(end,pos+n/sr+1.);bool metro=running&&metronome.load();int num=numerator.load(),den=denominator.load();double base=tempo.load(),beatStart=metro?quarterBeatsAt(master,base,pos):0,beatEnd=metro?quarterBeatsAt(master,base,pos+n/sr):0;auto meter=metro?meterAt(master,base,num,den,pos):MeterState{};auto* changes=metro?meterLane(master):nullptr;double nextMeter=std::numeric_limits<double>::infinity();if(changes)for(auto p:changes->points)if(p.time>pos){nextMeter=p.time;break;}double blockBpm=metro?tempoAt(master,base,pos):base;if(metro&&end<=pos)end=std::max(pos+n/sr,3600.);
 std::array<double,maxTracks> pl{},pr{},gl{},gr{};double ml=0,mr=0;auto prepare=[&](Track& t){applyAutomation(t,pos);for(auto& f:t.fx)if(!f.bypass){if(f.type==FX::EQ)for(int j=0;j<8;j++)coefficients(f.bands[j],sr,f.soloBand==j?6:-1);else if(reverbModel(f.type)){constexpr double delays[]={.0297,.0371,.0411,.0437};for(int k=0;k<4;k++){double scale=f.type==FX::PlateReverb?.55:f.type==FX::HallReverb?1.65:1.;double dl=delays[k]*scale,dr=dl+.0017*(k+1)*scale;f.revDelayL[k]=size_t(sr*dl);f.revDelayR[k]=size_t(sr*dr);f.revFbL[k]=double(std::pow(.001,dl/std::clamp(double(f.amount),.1,8.)));f.revFbR[k]=double(std::pow(.001,dr/std::clamp(double(f.amount),.1,8.)));}f.revDamp=std::clamp(f.p[0]/100,0.,.95);}}};for(size_t k=0;k<tracks.size();++k){auto& t=tracks[k];prepare(t);double g=db(channelParam(t,0,pos)),pan=channelParam(t,1,pos);gl[k]=g*std::min(1.,1-pan);gr[k]=g*std::min(1.,1+pan);}prepare(master);double mg=db(channelParam(master,0,pos)),mpan=channelParam(master,1,pos);// Block-oriented signal path: preserve insert order and feed VSTs genuine audio blocks.
 auto& left=scratch->left;auto& right=scratch->right;auto& mixL=scratch->mixL;auto& mixR=scratch->mixR;
 auto chain=[&](Track& t,double* l,double* r,int count,double at){for(auto& f:t.fx){if(f.bypass)continue;if(!f.externalDescription.empty()){if(f.external){auto sig=meterAt(master,base,num,den,at);f.external->process(l,r,count,at,tempoAt(master,base,at),sig.numerator,sig.denominator,running);}}else effectBlock(f,l,r,count,sr);}};
 for(int offset=0;offset<n&&(looping||pos<end);){if(looping&&pos>=loopEnd.load()-1e-9)pos=loopStart.load();double untilBoundary=looping?loopEnd.load()-pos:end-pos;int count=std::min({hostBlock,n-offset,int(std::min(double(hostBlock),std::max(1.,std::ceil(untilBoundary*sr-1e-7))))});if(looping){double remain=(loopEnd.load()-pos)*sr;if(remain>0)count=std::min(count,std::max(1,int(std::ceil(remain-1e-8))));}double at=pos;for(auto& x:left)std::fill_n(x.data(),count,0.);for(auto& x:right)std::fill_n(x.data(),count,0.);std::fill_n(mixL.data(),count,0.);std::fill_n(mixR.data(),count,0.);
 std::array<int,maxTracks> pdcLat{};int pdcMax=0;for(size_t j=0;j<tracks.size();++j){int s=0;for(auto& f:tracks[j].fx){if(f.type==FX::PitchCorrection){prepareTune(f,rate.load());f.tune.phase=int(j)*5+s;if(f.tune.dsp)f.tune.dsp->setPhase(f.tune.phase);}++s;}}if(running&&!take.active&&!monitoring){for(size_t j=0;j<tracks.size();++j){auto& tj=tracks[j];int s=0; /* todas as faixas contam (mesmo mudas/solo): mute/solo nao deslocam o alinhamento */for(auto& f:tj.fx)s+=insertLatency(f);pdcLat[j]=s;pdcMax=std::max(pdcMax,s);}}
 for(size_t j=0;j<tracks.size();++j){int k=order[j];auto& t=tracks[k];if(t.mute||!audible[k])continue;auto* l=left[k].data();auto* r=right[k].data();bool instRendered=false;if(running){const double blockEnd=at+count/sr;for(auto& c:t.clips){if(c.start>=blockEnd||c.start+c.duration()<=at)continue;if(!c.midiClip)blockSample(c,at,count,sr,l,r);}
 if(t.instrument&&!t.samplerTrack){const double blockBeat=quarterBeatsAt(master,base,at);const double blockBpmForInstrument=tempoAt(master,base,at);for(const auto& c:t.clips){if(!c.midiClip||c.midiPatternIndex<0||c.midiPatternIndex>=int(midiPatterns.size())||c.start>=blockEnd||c.start+c.duration()<=at)continue;const double clipBeat=quarterBeatsAt(master,base,c.start);const double localBeat=std::max(0.0,blockBeat-clipBeat);std::array<float,hostBlock> il{},ir{};instRendered=true;if(t.instrument->render(midiPatterns[size_t(c.midiPatternIndex)],localBeat,blockBpmForInstrument,count,il.data(),ir.data()))for(int i=0;i<count;++i){l[i]+=il[size_t(i)];r[i]+=ir[size_t(i)];}}}
  if(t.samplerTrack&&t.samplerLoaded&&!t.samplerSample.l.empty())for(const auto& c:t.clips){
   if(!c.midiClip||c.midiPatternIndex<0||c.midiPatternIndex>=int(midiPatterns.size())||c.start>=blockEnd)continue;
   const auto& pat=midiPatterns[size_t(c.midiPatternIndex)];
   const auto& sl=t.samplerSample.l;const auto& srch=t.samplerSample.r.size()==sl.size()?t.samplerSample.r:sl;
   double sampleRate=std::max(1.0,t.samplerSample.rate),root=double(t.samplerRoot),gain=std::clamp(t.samplerGain,0.0,2.0),bpmNow=std::clamp(tempo.load(),40.0,240.0);
   const double secPerBeat=60.0/bpmNow;
   for(size_t ni=0;ni<pat.notes.size();++ni){
    const auto& note=pat.notes[ni];
    double onset=c.start+note.startBeat*secPerBeat;
    double ratio=std::pow(2.0,(double(note.pitch)-root)/12.0);
    double noteOff=c.start+samplerNoteOffBeat(pat.notes,ni,t.samplerCutSelf)*secPerBeat;
    double release=std::clamp(t.samplerReleaseMs,0.0,10000.0)*.001;
    // Slide (FL-style): glide from the previous note instead of retriggering.
    // The previous note is cut at the slide onset; the slide note continues its
    // voice with a ratio gliding (linear in semitones) to the slide target over
    // the slide note's length, and the envelope keeps running from the previous
    // note's onset (no new attack). A slide with no previous note plays normally.
    const MidiNote* prev=nullptr;double prevOnset=onset,prevRatio=ratio;
    if(note.slide&&ni>0){const auto& pv=pat.notes[ni-1];if(pv.startBeat<=note.startBeat+1e-9){prev=&pv;prevOnset=c.start+pv.startBeat*secPerBeat;prevRatio=std::pow(2.0,(double(pv.pitch)-root)/12.0);}}
    double effOff=noteOff;
    if(ni+1<pat.notes.size()&&pat.notes[ni+1].slide){double slideOn=c.start+pat.notes[ni+1].startBeat*secPerBeat;if(slideOn>onset&&slideOn<effOff)effOff=slideOn;}
    double effDuration=std::max(0.0,effOff-onset);
    double voiceGain=gain*(prev?double(prev->velocity):double(note.velocity))/127.0;
    if(onset>=blockEnd||effOff+release<=at)continue;
    // Sample position at the slide onset continues the previous note (exact when
    // the previous note was plain; an approximation when it was itself a slide).
    double startIx=prev?std::max(0.0,(onset-prevOnset)*sampleRate*prevRatio):0.0;
    for(int i=0;i<count;++i){
     double now=at+double(i)/sr;if(now<onset)continue;if(now>=effOff+release)continue;
     double elapsed=now-onset,env=0.0,ix=0.0;
     if(prev){
      double totalDur=std::max(0.0,effOff-prevOnset);
      env=samplerEnvelopeLevel(now-prevOnset,totalDur,t.samplerAttackMs,t.samplerHoldMs,t.samplerDecayMs,t.samplerSustain,t.samplerReleaseMs);
      ix=startIx+glideAdvance(prevRatio,ratio,effDuration,elapsed,sampleRate);
     }else{
      env=samplerEnvelopeLevel(elapsed,effDuration,t.samplerAttackMs,t.samplerHoldMs,t.samplerDecayMs,t.samplerSustain,t.samplerReleaseMs);
      ix=elapsed*sampleRate*ratio;
     }
     if(ix>=double(sl.size()))continue;
     size_t q=size_t(ix),q2=std::min(q+1,sl.size()-1);double frac=ix-double(q);
     l[i]+=(sl[q]+frac*(sl[q2]-sl[q]))*voiceGain*env;
     r[i]+=(srch[q]+frac*(srch[q2]-srch[q]))*voiceGain*env;
    }
   }
  }
 if(!t.samplerTrack&&!t.instrument)for(const auto& c:t.clips){ // Rack / kit de bateria: notas do padrao tocam o sample do canal com o mesmo pitch
  if(!c.midiClip||c.midiPatternIndex<0||c.midiPatternIndex>=int(midiPatterns.size())||c.start>=blockEnd)continue;
  const auto& pat=midiPatterns[size_t(c.midiPatternIndex)];if(pat.channels.empty())continue;const double bpmNow=std::clamp(tempo.load(),40.0,240.0);
  for(const auto& note:pat.notes){
   int ci=-1;for(size_t q=0;q<pat.channels.size();++q)if(pat.channels[q].pitchFor(q)==note.pitch){ci=int(q);break;}
   if(ci<0)continue;const auto& ch=pat.channels[size_t(ci)];const size_t frames=ch.sampleL.size();if(ch.mute||frames==0)continue;
   const double onset=c.start+note.startBeat*60.0/bpmNow;if(onset>=blockEnd)continue;const double rateS=std::max(1.0,ch.sampleRate);if(onset+double(frames)/rateS<=at)continue;
   const double gain=db(ch.gain)*double(note.velocity)/127.0,lg=gain*std::min(1.0,1.0-ch.pan),rg=gain*std::min(1.0,1.0+ch.pan);
   const double* L=ch.sampleL.data();const double* R=ch.sampleR.size()==frames?ch.sampleR.data():L;
   for(int i=0;i<count;++i){double ix=(at+double(i)/sr-onset)*rateS;if(ix<-1e-6||ix>=double(frames))continue;if(ix<0)ix=0;const size_t q=size_t(ix),q2=std::min(q+1,frames-1);const double fr=ix-double(q);l[i]+=(L[q]+fr*(L[q2]-L[q]))*lg;r[i]+=(R[q]+fr*(R[q2]-R[q]))*rg;}
  }
 }
}
 // Notas ao vivo: instrumento VST (sem clipe tocando neste bloco) e vozes de sample (sampler / kit / audicao) passam pelos efeitos da faixa
 if(t.instrument&&!t.samplerTrack&&!instRendered&&k==liveTrack.load()&&wallSeconds()<liveUntil.load()){static const MidiPattern emptyPattern;std::array<float,hostBlock> il{},ir{};if(t.instrument->render(emptyPattern,0.0,std::clamp(tempo.load(),40.0,240.0),count,il.data(),ir.data()))for(int i=0;i<count;++i){l[i]+=il[size_t(i)];r[i]+=ir[size_t(i)];}}
 for(auto& v:voices)if(v.active&&v.track==k)mixVoice(v,l,r,count,sr);
 if(monitoring&&k==monitorTrack)for(int i=0;i<count;++i){l[i]+=input[offset+i];r[i]+=input[offset+i];}chain(t,l,r,count,at);if(pdcMax>0)pdcApply(t.pdc,l,r,count,pdcMax-pdcLat[k]);else if(t.pdc.active)pdcApply(t.pdc,l,r,count,0);for(int i=0;i<count;++i){l[i]*=gl[k];r[i]*=gr[k];pl[k]=std::max(pl[k],std::abs(l[i]));pr[k]=std::max(pr[k],std::abs(r[i]));}auto send=[&](int dest,double gain){auto* dl=dest>=0&&dest<int(tracks.size())?left[dest].data():mixL.data();auto* dr=dest>=0&&dest<int(tracks.size())?right[dest].data():mixR.data();for(int i=0;i<count;++i){dl[i]+=l[i]*gain;dr[i]+=r[i]*gain;}};send(t.output,1);for(auto& x:t.sends)send(x.dest,db(x.gain));}

 for(auto& v:voices)if(v.active&&v.track<0)mixVoice(v,mixL.data(),mixR.data(),count,sr);
 chain(master,mixL.data(),mixR.data(),count,at);for(int j=0;j<count;++j,pos+=1/sr){int i=offset+j;double l=mixL[j]*(master.mute?0:mg*std::min(1.,1-mpan)),r=mixR[j]*(master.mute?0:mg*std::min(1.,1+mpan));ml=std::max(ml,std::abs(l));mr=std::max(mr,std::abs(r));if(metro&&pos>=nextMeter){meter=meterAt(master,base,num,den,pos);nextMeter=std::numeric_limits<double>::infinity();if(changes)for(auto p:changes->points)if(p.time>pos+1e-9){nextMeter=p.time;break;}}double click=metro?double(clickSample((beatStart+(beatEnd-beatStart)*i/n-meter.originQuarter)*meter.denominator/4,meter.numerator,blockBpm,meter.denominator))*std::clamp(metronomeGain.load(),0.0,2.0):0;outL[i]=std::clamp((outR?l:(l+r)*.5)+click,-1.,1.);if(outR)outR[i]=std::clamp(r+click,-1.,1.);double kl=filter(loudHP,filter(loudShelf,l,0),0),kr=filter(loudHP,filter(loudShelf,r,1),1);loudBlock+=double(kl)*kl+double(kr)*kr;if(++loudN>=int(sr*.4)){double mean=loudBlock/loudN;if(mean>std::pow(10.,(-70+.691)/10)){loudSum+=mean;++loudBlocks;}if(loudBlocks)lufs=double(-.691+10*std::log10(loudSum/loudBlocks));loudBlock=0;loudN=0;}}offset+=count;if(looping&&pos>=loopEnd.load()-1e-9)pos=loopStart.load();}
 for(size_t k=0;k<maxTracks;k++){meterL[k]=pl[k];meterR[k]=pr[k];meters[k]=std::max(pl[k],pr[k]);}masterL=ml;masterR=mr;masterMeter=std::max(ml,mr);if(running){position=pos;if(!looping&&pos>=end&&!take.active){
  // Natural completion must leave the playhead at the actual end position.
  // Previously it snapped back to the old play-start anchor, which made the
  // next Play appear to resume from the wrong place.
  anchor=pos;position=pos;playing=false;
 }} }
  // Hardware callbacks are commonly float32; conversion happens only at the device boundary.
  void render(float* outL,float* outR,int n,const float* input=nullptr){
   std::array<double,hostBlock> dl{},dr{},di{};
   for(int offset=0;offset<n;){
    int count=std::min(hostBlock,n-offset);
    if(input)for(int i=0;i<count;++i)di[size_t(i)]=input[offset+i];
    render(dl.data(),dr.data(),count,input?di.data():nullptr);
    for(int i=0;i<count;++i){outL[offset+i]=float(dl[size_t(i)]);if(outR)outR[offset+i]=float(dr[size_t(i)]);}
    offset+=count;
   }
  }
};

// ---- Split Drum Rack by Channel (FL Studio style) --------------------------------
// Caller must hold e.mutex. For every non-empty rack channel (notes + a sample)
// in pattern `patternIndex`, creates a new pattern containing only that
// channel's notes and a new SAMPLER track ("Drum Rack - <channel>") whose sample
// is the channel's sample and whose root is the channel's pitch. Because the new
// tracks are sampler tracks, moving a note up/down in the Piano Roll transposes
// that channel's sample (existing sampler ratio logic) instead of going silent,
// which is what happened on the single rack track (a note only sounded when its
// pitch matched a channel exactly). The original pattern/track are left untouched:
// the user can mute or delete the original "Drum Rack" track afterwards.
// Returns the number of tracks created (0 + error string when nothing could be split).
inline int splitRackByChannel(Engine& e,int patternIndex,double clipStart,std::string& error){
 error.clear();
 if(patternIndex<0||patternIndex>=int(e.midiPatterns.size())){error="No pattern selected";return 0;}
 if(e.tracks.size()>=maxTracks){error="Track limit reached";return 0;}
 const MidiPattern& src=e.midiPatterns[size_t(patternIndex)];
 struct Chan{std::string name;double gain=0,pan=0,rate=44100;int pitch=60;AudioData l,r;std::vector<MidiNote> notes;};
 std::vector<Chan> chans;
 for(size_t q=0;q<src.channels.size();++q){
  const auto& ch=src.channels[q];const int pitch=ch.pitchFor(q);
  std::vector<MidiNote> ns;for(const auto& n:src.notes)if(n.pitch==pitch)ns.push_back(n);
  if(ns.empty()||ch.sampleL.empty())continue;
  chans.push_back(Chan{ch.name,ch.gain,ch.pan,ch.sampleRate,pitch,ch.sampleL,ch.sampleR,std::move(ns)});
 }
 if(chans.empty()){error="No rack channel with notes and a sample to split";return 0;}
 // NB: e.midiPatterns.push_back() below can reallocate, which would dangle
 // the `src` reference - copy the scalars we still need before the loop.
 const std::string srcName=src.name;const int srcSteps=src.lengthSteps,srcPerBeat=src.stepsPerBeat;
 const double beats=double(srcSteps)/double(std::max(1,srcPerBeat));
 const double bpm=std::clamp(e.tempo.load(),40.0,240.0);
 int created=0;
 for(auto& ch:chans){
  if(e.tracks.size()>=maxTracks)break;
  MidiPattern np;np.name=srcName+" - "+ch.name;np.lengthSteps=srcSteps;np.stepsPerBeat=srcPerBeat;
  InstrumentChannel ic;ic.name=ch.name;ic.gain=ch.gain;ic.pan=ch.pan;ic.pitch=ch.pitch;ic.sampleL=ch.l;ic.sampleR=ch.r;ic.sampleRate=ch.rate;ic.sampleName=ch.name;
  np.channels.push_back(std::move(ic));np.notes=ch.notes;
  const int newIdx=int(e.midiPatterns.size());e.midiPatterns.push_back(std::move(np));
  Track nt;nt.name="Drum Rack - "+ch.name;nt.samplerTrack=true;nt.samplerLoaded=true;nt.samplerRoot=ch.pitch;
  /* Drum one-shots must hit instantly like the rack does - the sampler's
     default 5 ms attack would soften every transient. */
  nt.samplerAttackMs=0;nt.samplerHoldMs=0;nt.samplerDecayMs=0;nt.samplerSustain=1;
  nt.samplerGain=std::clamp(db(ch.gain),0.0,2.0);nt.samplerSample.rate=ch.rate;nt.samplerSample.l=ch.l;nt.samplerSample.r=ch.r;nt.samplerSample.name=ch.name;
  Clip clip;clip.name=ch.name;clip.rate=44100;clip.start=clipStart;clip.midiClip=true;clip.midiPatternIndex=newIdx;clip.midiDuration=beats;clip.midiTempo=bpm;
  nt.clips.push_back(std::move(clip));
  e.tracks.push_back(std::move(nt));++created;
 }
 if(created==0)error="Track limit reached";
 return created;
}
}
