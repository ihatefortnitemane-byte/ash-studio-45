#pragma once
// A$H Tune 45 - motor nativo de correcao de pitch para a A$H Studio 45.
//
// Mesmo algoritmo do plugin VST3 "A$H Tune 45": deteccao de pitch monofonica
// (YIN, com faixa por tipo de voz), snap para a escala e troca de pitch com o
// SoundTouch (preservando a duracao). Aqui ele roda dentro da DAW como efeito
// de insert, amostra a amostra, sem depender do JUCE (para poder ser testado
// pelos testes "core" da DAW).
//
// SoundTouch e LGPL-2.1: mantenha a licenca/avisos ao distribuir a DAW.
#include <SoundTouch.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <atomic>
#include <memory>
#include <vector>

namespace ash {

class AshTune45 {
public:
 struct Params {
  double amount = 1.0;        // 0..1  quanto da correcao e aplicada
  double responseMs = 45.0;   // 1..250 ms  tempo para "travar" na nota (menor = mais robotico)
  int root = 0;               // 0..11  C..B
  int scale = 0;              // 0 Cromatica, 1 Maior, 2 Menor
  double humanizeCents = 0.0; // zona morta em cents onde a nota nao e corrigida
  int voice = 0;              // 0 Auto, 1 Low Male, 2 Baritone, 3 Tenor, 4 Countertenor, 5 Alto, 6 Mezzo, 7 Soprano
  double wet = 1.0;           // 0..1
 };

 static constexpr int kBlock = 128;        // quadros por chamada ao SoundTouch
 static constexpr int kPrebuffer = 256;    // quadros acumulados antes de comecar a tocar o processado
 static constexpr int kWindow = 1536;      // tamanho maximo dos buffers de analise
 static constexpr int kAnalysis = 768;
 static constexpr int kAnalysisFast = 512;  // modo robotico (Response <= 12 ms): analise a ~16 kHz, mesma janela de ~32 ms     // janela de analise (amostras ja decimadas, ~32 ms)

 void prepare(double sampleRate) {
  sr_ = std::clamp(sampleRate, 8000.0, 384000.0);
  mixCoeff_ = 1.0f - std::exp(-1.0f / float(sr_ * 0.010)); // R11: era recalculado por amostra em process()
  ringSize_ = std::max(16384, int(std::ceil(sr_ * 0.5)));
  ring_.assign(size_t(ringSize_), 0.0f);
  dryL_.assign(size_t(ringSize_), 0.0f);
  dryR_.assign(size_t(ringSize_), 0.0f);
  // Analise a ~24 kHz: ~4x menos CPU que a 48 kHz, sem perder precisao (interpolacao parabolica).
  decimation_ = std::max(1, int(std::lround(sr_ / 24000.0)));
  window_ = kAnalysis * decimation_;
  analysisInterval_ = std::max(1, int(std::lround(sr_ * 0.010)));
  analysisFast_ = std::max(1, int(std::lround(sr_ * 0.006)));
  decimationFast_ = std::max(1, int(std::lround(sr_ / 16000.0)));
  analysisPhase_ = 0;
  inBlock_.assign(size_t(kBlock) * 2, 0.0f);
  outScratch_.assign(size_t(8192) * 2, 0.0f);
  fifoCapacity_ = std::max(65536, int(sr_ * 2));
  fifo_.assign(size_t(fifoCapacity_) * 2, 0.0f);

  st_ = std::make_unique<soundtouch::SoundTouch>();
  st_->setSampleRate(uint(sr_));
  st_->setChannels(2);
  st_->setTempo(1.0f);
  st_->setRate(1.0f);
  st_->setPitch(1.0f);
 // R11: desliga o AA filter do SoundTouch (SETTING_USE_AA_FILTER,0).
 // O filtro FIR anti-alias do rate-transposer e pulado; p/ correcao de
 // pitch de poucos semitons o aliasing e desprezivel e o custo some.
 // (QuickSeek NAO e ligado: ele muda os pontos de emenda do WSOLA e a
 // latencia real deixa de bater com a medida no warm-up — o teste
 // native_tune45_latency quebra em 22050/44100. Medido aqui.)
 st_->setSetting(SETTING_USE_AA_FILTER,0);
  // Aquecimento determinístico: alimenta silencio ate o SoundTouch entregar o
  // primeiro audio (e kPrebuffer quadros). Esse instante e a latencia real entre
  // entrada e saida (medida: ~93 ms a 44,1 kHz), e a usamos para alinhar o dry.
  int fed = 0;
  std::vector<float> zeros(size_t(kBlock) * 2, 0.0f);
  int produced = 0;
  while (produced < kPrebuffer && fed < (1 << 20)) {
   st_->putSamples(zeros.data(), uint(kBlock));
   fed += kBlock;
   produced += int(st_->numSamples());
   while (st_->numSamples() > 0) {
    if (st_->receiveSamples(outScratch_.data(), 8192) == 0) break;
   }
  }
  latency_ = std::min(std::max(0, fed - 1), ringSize_ - 4);
  reset();
 }

 void reset() {
  std::fill(ring_.begin(), ring_.end(), 0.0f);
  std::fill(dryL_.begin(), dryL_.end(), 0.0f);
  std::fill(dryR_.begin(), dryR_.end(), 0.0f);
  std::fill(fifo_.begin(), fifo_.end(), 0.0f);
  if (st_) {
   st_->clear();
   st_->setPitch(1.0f);
  }
  writePos_ = blockFill_ = 0;
  sinceAnalysis_ = analysisPhase_;
  fifoRead_ = fifoWrite_ = fifoFrames_ = 0;
  started_ = false;
  detectedHz_ = 0.0f;
  targetRatio_ = smoothedRatio_ = 1.0f;
  processedMix_ = 0.0f;
 }

 // Escalona o instante da analise (fase deterministica por faixa/slot, definida pela DAW antes do 1o audio):
 // varias vozes nao disputam o mesmo bloco de audio. So vale antes de processar a primeira amostra.
 void setPhase(int seed) {
  if (processed_ || analysisFast_ <= 0) return;
  analysisPhase_ = int((unsigned(seed) * 53u) % unsigned(analysisFast_));
  sinceAnalysis_ = analysisPhase_;
 }
 bool prepared() const { return bool(st_); }
 double sampleRate() const { return sr_; }
 int latencySamples() const { return latency_; }
 double pitchHz() const { return detectedHz_; }
 double pitchRatio() const { return smoothedRatio_; }
 void setParams(const Params& p) { params_ = p; }

 void process(double& l, double& r) {
  if (!st_) return;
  processed_ = true;
  ring_[size_t(writePos_)] = float(0.5 * (l + r));
  dryL_[size_t(writePos_)] = float(l);
  dryR_[size_t(writePos_)] = float(r);
  writePos_ = (writePos_ + 1) % ringSize_;

  inBlock_[size_t(blockFill_) * 2] = float(l);
  inBlock_[size_t(blockFill_) * 2 + 1] = float(r);
  ++blockFill_;

  // Retune rapido (modo robotico): analisa o pitch com mais frequencia para travar na nota mais cedo.
  if (++sinceAnalysis_ >= (params_.responseMs <= 12.0 ? analysisFast_ : analysisInterval_)) {
   sinceAnalysis_ = 0;
   analyse();
  }
  if (blockFill_ >= kBlock) flushBlock();

  if (!started_ && fifoFrames_ >= kPrebuffer) started_ = true;
  const bool has = started_ && fifoFrames_ > 0;
  float pl = 0.0f, pr = 0.0f;
  if (has) {
   pl = fifo_[size_t(fifoRead_) * 2];
   pr = fifo_[size_t(fifoRead_) * 2 + 1];
   fifoRead_ = (fifoRead_ + 1) % fifoCapacity_;
   --fifoFrames_;
  }

  // Dry alinhado com a latencia do processado.
  int idx = writePos_ - 1 - latency_;
  while (idx < 0) idx += ringSize_;
  const float dl = dryL_[size_t(idx)], dr = dryR_[size_t(idx)];

  // Transicao suave entre dry e processado (10 ms); evita cliques quando o
  // SoundTouch ainda nao tem audio pronto ou quando o Wet muda.
  const float target = has ? float(std::clamp(params_.wet, 0.0, 1.0)) : 0.0f;
  processedMix_ += (target - processedMix_) * mixCoeff_;
  processedMix_ = std::clamp(processedMix_, 0.0f, 1.0f);
  l = dl + ((has ? pl : dl) - dl) * processedMix_;
  r = dr + ((has ? pr : dr) - dr) * processedMix_;
 }

private:
 Params params_;
 double sr_ = 44100.0;
 std::unique_ptr<soundtouch::SoundTouch> st_;
 std::vector<float> ring_, dryL_, dryR_, inBlock_, outScratch_, fifo_;
 int ringSize_ = 0, writePos_ = 0, decimation_ = 1, window_ = kWindow, analysisInterval_ = 441;
 int analysisFast_ = 264, analysisPhase_ = 0, decimationFast_ = 3;
 int sinceAnalysis_ = 0, blockFill_ = 0, fifoCapacity_ = 0, fifoRead_ = 0, fifoWrite_ = 0, fifoFrames_ = 0, latency_ = 0;
 bool started_ = false, processed_ = false;
 float detectedHz_ = 0.0f, targetRatio_ = 1.0f, smoothedRatio_ = 1.0f, processedMix_ = 0.0f, mixCoeff_ = 0.0f;

 void flushBlock() {
  const float amount = float(std::clamp(params_.amount, 0.0, 1.0));
  const float ratio = 1.0f + (targetRatio_ - 1.0f) * amount;
  const float glideMs = float(std::clamp(params_.responseMs, 1.0, 250.0));
  const float smooth = 1.0f - std::exp(-float(kBlock) / float(sr_ * glideMs * 0.001));
  // Response <= 3 ms: trava instantaneamente na nota (efeito "hard tune" / robotico).
  if (params_.responseMs <= 3.0) smoothedRatio_ = ratio;
  else smoothedRatio_ += (ratio - smoothedRatio_) * smooth;
  st_->setPitchOctaves(std::log2(std::clamp(smoothedRatio_, 0.5f, 2.0f)));
  st_->putSamples(inBlock_.data(), uint(kBlock));
  blockFill_ = 0;
  const int cap = int(outScratch_.size() / 2);
  while (st_->numSamples() > 0) {
   const uint got = st_->receiveSamples(outScratch_.data(), uint(cap));
   if (got == 0) break;
   for (uint f = 0; f < got; ++f) {
    if (fifoFrames_ >= fifoCapacity_) break; // nunca descarta audio ja enfileirado
    fifo_[size_t(fifoWrite_) * 2] = outScratch_[size_t(f) * 2];
    fifo_[size_t(fifoWrite_) * 2 + 1] = outScratch_[size_t(f) * 2 + 1];
    fifoWrite_ = (fifoWrite_ + 1) % fifoCapacity_;
    ++fifoFrames_;
   }
  }
 }

 void analyse() {
  const bool fast = params_.responseMs <= 12.0;
  const int n = fast ? kAnalysisFast : kAnalysis, dec = fast ? decimationFast_ : decimation_;
  const int span = n * dec;
  if (ringSize_ < span) return;
  float x[kWindow];
  const int start = (writePos_ - span + ringSize_) % ringSize_;
  for (int i = 0; i < n; ++i) {
   // media das amostras do bloco decimado (filtro anti-alias simples)
   float acc = 0.0f;
   for (int k = 0; k < dec; ++k) acc += ring_[size_t((start + i * dec + k) % ringSize_)];
   x[i] = acc / float(dec);
  }
  // Silencio / ruido muito baixo: nao ha pitch a detectar (pula o YIN, que e a parte mais cara).
  float energy = 0.0f;
  for (int i = 0; i < n; ++i) energy += x[i] * x[i];
  if (energy < 1.0e-6f * float(n)) detectedHz_ = 0.0f;
  else detectedHz_ = estimatePitchHz(x, n, sr_ / double(dec));
  // Em consoantes/queda do detector mantem o ultimo alvo (evita saltos de razao).
  if (detectedHz_ > 0.0f) targetRatio_ = targetRatioFor(detectedHz_);
 }

 float estimatePitchHz(const float* x, int n, double analysisRate) const {
  if (!x || n < 256 || analysisRate <= 0.0) return 0.0f;
  n = std::min(n, int(kWindow));
  static constexpr float ranges[][2] = {
   {65.0f, 1000.0f}, {55.0f, 260.0f}, {65.0f, 330.0f}, {75.0f, 440.0f},
   {90.0f, 550.0f}, {100.0f, 600.0f}, {120.0f, 750.0f}, {140.0f, 1000.0f}};
  const int voice = std::clamp(params_.voice, 0, 7);
  const float expectedMin = ranges[voice][0], expectedMax = ranges[voice][1];
  const int minLag = std::max(2, int(std::floor(analysisRate / expectedMax)));
  const int maxLag = std::min(n / 2 - 1, int(std::ceil(analysisRate / expectedMin)));
  if (maxLag <= minLag) return 0.0f;

  float mean = 0.0f;
  for (int i = 0; i < n; ++i) mean += x[i];
  mean /= float(n);
  float centered[kWindow];
  float diff[kWindow / 2 + 1] = {};
  float cmnd[kWindow / 2 + 1] = {};
  for (int i = 0; i < n; ++i) centered[i] = x[i] - mean;
  for (int lag = 1; lag <= maxLag; ++lag) {
   double sum = 0.0;
   for (int i = 0; i < n - lag; ++i) {
    const float d = centered[i] - centered[i + lag];
    sum += double(d) * d;
   }
   diff[lag] = float(sum);
  }
  double running = 0.0;
  cmnd[0] = 1.0f;
  for (int lag = 1; lag <= maxLag; ++lag) {
   running += diff[lag];
   cmnd[lag] = running > 1.0e-12 ? diff[lag] * float(lag) / float(running) : 1.0f;
  }

  int bestLag = 0;
  for (int lag = minLag; lag < maxLag; ++lag) {
   if (cmnd[lag] < 0.15f) {
    while (lag + 1 < maxLag && cmnd[lag + 1] < cmnd[lag]) ++lag;
    bestLag = lag;
    break;
   }
  }
  if (!bestLag) {
   float best = 0.28f;
   for (int lag = minLag; lag <= maxLag; ++lag)
    if (cmnd[lag] < best) { best = cmnd[lag]; bestLag = lag; }
  }
  // Se o registro escolhido nao tem periodicidade convincente, tenta a faixa vocal inteira.
  if (!bestLag || cmnd[bestLag] > 0.28f) {
   const int gMin = std::max(2, int(std::floor(analysisRate / 1000.0)));
   const int gMax = std::min(n / 2 - 1, int(std::ceil(analysisRate / 65.0)));
   float best = 0.28f;
   bestLag = 0;
   for (int lag = gMin; lag <= gMax; ++lag)
    if (cmnd[lag] < best) { best = cmnd[lag]; bestLag = lag; }
  }
  if (!bestLag || cmnd[bestLag] > 0.28f) return 0.0f;

  float refined = float(bestLag);
  if (bestLag > 1 && bestLag < maxLag) {
   const float a = cmnd[bestLag - 1], b = cmnd[bestLag], c = cmnd[bestLag + 1];
   const float den = a - 2.0f * b + c;
   if (std::abs(den) > 1.0e-9f) refined += 0.5f * (a - c) / den;
  }
  if (refined <= 0.0f) return 0.0f;
  const float hz = float(analysisRate / refined);
  return (hz >= 65.0f && hz <= 1000.0f) ? hz : 0.0f;
 }

 float targetRatioFor(float hz) const {
  if (hz < 65.0f || hz > 1000.0f) return 1.0f;
  const int root = std::clamp(params_.root, 0, 11);
  const int scale = std::clamp(params_.scale, 0, 2);
  const float midi = 69.0f + 12.0f * std::log2(hz / 440.0f);
  const int nearest = int(std::lround(midi));
  int best = nearest;
  float distance = 100.0f;
  for (int note = nearest - 12; note <= nearest + 12; ++note) {
   const int pc = ((note - root) % 12 + 12) % 12;
   const bool allowed = scale == 0 || (scale == 1 ? ((0xAB5 >> pc) & 1) : ((0x5AD >> pc) & 1));
   const float d = std::abs(float(note) - midi);
   if (allowed && d < distance) { distance = d; best = note; }
  }
  // "Humanize": zona morta em cents ao redor da nota alvo.
  float cents = (float(best) - midi) * 100.0f;
  const float dead = float(std::max(0.0, params_.humanizeCents));
  if (std::abs(cents) <= dead) cents = 0.0f;
  else cents -= std::copysign(dead, cents);
  return std::pow(2.0f, cents / 1200.0f);
 }
};

// Guarda o motor dentro de ash::Insert. A copia NAO copia o estado de audio: quem
// copia (undo/exportacao/duplicar faixa) recebe um slot vazio e o motor e criado
// de novo, na primeira amostra processada. Assim copias nunca compartilham filtros.
struct AshTuneSlot {
 std::unique_ptr<AshTune45> dsp;
 int phase = 0; // definido pela DAW (faixa/slot) a cada bloco; nao faz parte do projeto
 AshTuneSlot() = default;
 AshTuneSlot(const AshTuneSlot&) {}
 AshTuneSlot& operator=(const AshTuneSlot&) { dsp.reset(); return *this; }
 AshTuneSlot(AshTuneSlot&&) noexcept = default;
 AshTuneSlot& operator=(AshTuneSlot&&) noexcept = default;
};

} // namespace ash
