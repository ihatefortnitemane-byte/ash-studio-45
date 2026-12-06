// TestTemp.hpp — caminhos temporarios portateis para os testes do motor.
// std::filesystem so existe a partir do macOS 10.15, mas o deployment target
// e 10.13: fora do Windows estes helpers usam so <cstdio>/<cstdlib> e strings
// comuns, entao os testes linkam no SDK 10.13 (CI macOS e osxcross). No
// Windows o comportamento e identico ao anterior (temp_directory_path).
// (Round 10 — corrige o build dos testes no job macOS do CI.)
#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <filesystem>
#endif
namespace ash_test {
// Caminho de um arquivo temporario com o nome dado.
inline std::string tmpFile(const char* name){
#ifdef _WIN32
  return (std::filesystem::temp_directory_path()/name).string();
#else
  const char* d=std::getenv("TMPDIR");
  std::string dir=(d&&*d)?d:"/tmp";
  if(!dir.empty()&&dir.back()!='/')dir+='/';
  return dir+name;
#endif
}
inline void removeFile(const std::string& p){
#ifdef _WIN32
  std::error_code ec;std::filesystem::remove(p,ec);
#else
  std::remove(p.c_str());
#endif
}
inline unsigned long long fileSize(const std::string& p){
#ifdef _WIN32
  std::error_code ec;auto s=std::filesystem::file_size(p,ec);
  return ec?0:static_cast<unsigned long long>(s);
#else
  std::FILE* f=std::fopen(p.c_str(),"rb");if(!f)return 0;
  std::fseek(f,0,SEEK_END);long n=std::ftell(f);std::fclose(f);
  return n<0?0:static_cast<unsigned long long>(n);
#endif
}
// Caminho de um arquivo ao lado do fonte do teste (ex.: "fixtures/old_v13.ash45n"),
// a partir de __FILE__, sem std::filesystem.
inline std::string sourceFile(const char* file,const char* rel){
  std::string d(file);
  std::size_t slash=d.find_last_of("/\\");
  std::string dir=(slash==std::string::npos)?std::string():d.substr(0,slash+1);
  return dir+rel;
}
} // namespace ash_test
