# Guia de Distribuição — ASH Studio 45 Native

> Como colocar a DAW para o mundo baixar e instalar no **Windows**, **Linux**
> (qualquer distro, via AppImage) e **macOS** (Intel antigo e Apple Silicon),
> usando o GitHub para compilar tudo automaticamente.
>
> Você só precisa fazer isso **uma vez** para publicar a primeira versão.
> Depois, cada nova versão são 3 comandos.

---

## 1. O que o usuário vai baixar

| Sistema | Arquivo | Como instala |
|---|---|---|
| Windows 10/11 (64 bits) | `ASH-Studio-45-Native-vX.Y.Z-windows-x64.zip` | Baixa, extrai, abre o `.exe` |
| Linux (qualquer distro) | `ASH-Studio-45-Native-vX.Y.Z-linux-x86_64.AppImage` | Baixa, dá permissão de execução, abre |
| macOS 10.13+ Intel e M1+ | `ASH-Studio-45-Native-vX.Y.Z-macos-universal.dmg` | Abre o `.dmg`, arrasta o app para Aplicativos |

Os 3 arquivos são gerados **automaticamente** pelo GitHub Actions quando você
cria uma versão (tag `v...`). Você não precisa compilar no seu PC para
distribuir — só precisa enviar o código para o GitHub (passo 4).

---

## 2. Preparar a versão (fazer 1 vez por lançamento)

### 2.1 Subir o número da versão

A versão atual é **0.3.16**. Para a primeira versão pública, use **0.3.17**.
Troque em 2 lugares:

1. `CMakeLists.txt`, linha do `project`:
   ```cmake
   project(ASH45Native VERSION 0.3.17 LANGUAGES C CXX)
   ```
2. `src/Main.cpp`, na janela "About" (procure por `0.3.16-dev`, são 2 ocorrências:
   o texto do About e o `getApplicationVersion()`):
   ```cpp
   "A$H Studio 45 Native\nVersion 0.3.17\n\n..."
   return "0.3.17";
   ```

Nas próximas versões, repita com 0.3.18, 0.3.19… (ou 0.4.0 quando for uma
mudança grande, 1.0.0 quando você considerar "pronta").

### 2.2 Testar antes de publicar (recomendado)

No Windows (Prompt de Comando do Desenvolvedor do Visual Studio 2026,
dentro da pasta do projeto):

```bat
build.bat tests
build.bat
```

O primeiro roda os 37 testes do motor; o segundo compila o app. Se os dois
passarem, pode publicar.

---

## 3. Criar a conta e o repositório no GitHub

1. Abra https://github.com e crie uma conta (se ainda não tiver). É grátis.
2. Clique no **+** no canto superior direito → **New repository**.
3. Nome do repositório: `ash-studio-45` (ou `ASH45-Native`, como preferir).
4. Descrição (opcional): `ASH Studio 45 Native — DAW feita em C++ com JUCE`.
5. Deixe **Public** (para qualquer pessoa baixar) e **não** marque
   "Add a README" nem "Add .gitignore" (o projeto já tem os seus).
6. Clique em **Create repository**. O GitHub vai mostrar uma página com
   comandos — você vai usar os da seção 4.

> **A pasta `JUCE/` não vai para o GitHub de propósito.** Ela tem 102 MB e
> está no `.gitignore`. Quem baixar o código (e o próprio GitHub Actions)
> baixa o JUCE 8.0.10 automaticamente durante o build. Na sua máquina, a
> pasta `JUCE/` continua lá e o `build.bat` usa ela — nada muda para você.

---

## 4. Enviar o código para o GitHub (primeira vez)

Instale o Git para Windows (https://git-scm.com/download/win, instale com
as opções padrão). Depois, no Prompt de Comando, dentro da pasta do projeto:

```bat
git init
git add .
git commit -m "ASH Studio 45 Native 0.3.17 — primeira versao publica"
git branch -M main
git remote add origin https://github.com/SEU-USUARIO/ash-studio-45.git
git push -u origin main
```

Troque `SEU-USUARIO` pelo seu nome de usuário do GitHub. Na primeira vez,
o Git vai pedir login — use seu usuário e senha (ou o token que o GitHub
pedir; ele mostra como criar um em https://github.com/settings/tokens).

Confira no navegador: o código tem que aparecer em
`https://github.com/SEU-USUARIO/ash-studio-45`.

### Nas próximas vezes (quando mudar o código)

```bat
git add .
git commit -m "descreva o que mudou"
git push
```

---

## 5. Publicar uma versão (a parte mágica)

Cada versão é uma **tag** — um marcador com o número da versão. Criar a tag
dispara o GitHub Actions, que compila Windows, Linux e macOS sozinho.

```bat
git tag v0.3.17
git push origin v0.3.17
```

Depois acompanhe em: `https://github.com/SEU-USUARIO/ash-studio-45/actions`

- Os 3 trabalhos (`Windows x64`, `Linux AppImage`, `macOS universal`) levam
  de 10 a 25 minutos no total.
- Quando os 3 ficarem verdes, o trabalho `Publicar Release` cria a Release
  automaticamente, com os 3 arquivos anexados.
- A Release aparece em:
  `https://github.com/SEU-USUARIO/ash-studio-45/releases`

Se algum trabalho ficar vermelho, clique nele e leia o log — o erro aparece
no final. Os erros mais comuns são: tag criada antes do `git push` do código
(o Actions não achou o código novo) e falta de permissão (o repositório
precisa de `Settings → Actions → General → Workflow permissions → Read and
write permissions` para o trabalho de Release poder publicar).

> **Versão manual (sem esperar o Actions):** em `Actions → Build ASH Studio 45
> → Run workflow` dá para rodar o build sem criar tag — útil para testar se
> o CI está funcionando. Os arquivos ficam em "Artifacts" na página da
> execução (a Release só é criada quando é tag `v*`).

---

## 6. Como o usuário instala

### Windows

1. Baixa o `.zip` da Release e extrai (botão direito → Extrair tudo).
2. Abre `ASH Studio 45 Native.exe`.
3. **SmartScreen:** como o app não é assinado digitalmente, o Windows mostra
   "O Windows protegeu o computador". Clique em **"Mais informações"** e
   depois em **"Executar assim mesmo"**. É só na primeira vez.
4. Não precisa instalar nada além disso — o `.exe` já leva tudo junto
   (o build usa o runtime do Visual C++ estático, então **não** precisa
   baixar o "Visual C++ Redistributable").

### Linux (qualquer distro: Ubuntu, Debian, Fedora, Arch, CachyOS…)

1. Baixa o `.AppImage` da Release.
2. Dá permissão de execução (num terminal, na pasta do arquivo):
   ```bash
   chmod +x ASH-Studio-45-Native-*.AppImage
   ```
   ou botão direito → Propriedades → Permissões → "Permitir executar como
   programa".
3. Dá dois cliques (ou roda `./ASH-Studio-45-Native-*.AppImage` no terminal).
4. **Não precisa instalar nada nem compilar.** O AppImage leva o programa e
   as bibliotecas que ele precisa dentro do próprio arquivo. Funciona no
   CachyOS/LXQt, no Ubuntu, no Fedora, etc.
5. Requisitos mínimos do sistema: Linux 64 bits com glibc 2.35+ (qualquer
   distro de 2022 para cá) e um servidor gráfico X11 ou Wayland (com XWayland).
   Placa de som com ALSA ou JACK (o JACK é opcional).
6. Para desinstalar: é só apagar o arquivo `.AppImage`.

### macOS (Intel High Sierra 10.13+ e Apple Silicon M1+)

1. Baixa o `.dmg` da Release e abre (dois cliques).
2. Arrasta o `ASH Studio 45 Native.app` para a pasta **Aplicativos**.
3. **Gatekeeper:** como o app não é assinado pela Apple, na primeira vez o
   macOS pode dizer que "não é possível verificar o desenvolvedor". Para
   abrir: botão direito no app → **Abrir** → **Abrir** na janela de
   confirmação. Depois disso ele abre normalmente.
4. Um único arquivo serve para os dois tipos de Mac (Intel antigo e M1+):
   é um binário "universal".
5. **Plugins:** no Mac, use a versão **VST3** dos seus plugins. Plugins
   Audio Unit (AU) não são listados pelo gerenciador de plugins da DAW.
6. Requisito: macOS 10.13 (High Sierra) ou mais novo no Intel; macOS 11
   (Big Sur) ou mais novo no Apple Silicon (é o mínimo que um Mac M1 roda).

### Sobre assinar o app (opcional, para o futuro)

Hoje o app **não é assinado** — por isso Windows e macOS mostram o aviso na
primeira abertura. Isso é normal para apps independentes e não impede o uso.
Se um dia você quiser remover esses avisos:

- **macOS:** precisa do **Apple Developer Program (US$ 99/ano)** para
  assinar e "notarizar" o app na Apple. Com isso, o Gatekeeper não reclama
  mais. Sem pagar, não há como assinar — o aviso do botão direito continua.
- **Windows:** precisa de um **certificado de assinatura de código**
  (a partir de ~US$ 100/ano em autoridades como Sectigo/DigiCert) para
  assinar o `.exe`. Sem ele, o SmartScreen continua aparecendo na primeira
  vez.

Não é obrigatório para distribuir — só tira o aviso. Decida depois, quando
a DAW já tiver usuários.

---

## 7. Próxima versão (resumo)

1. Muda o código e testa (`build.bat tests` + `build.bat`).
2. Sobe a versão no `CMakeLists.txt` e no `src/Main.cpp` (seção 2.1).
3. `git add .` → `git commit -m "..."` → `git push`.
4. `git tag v0.3.18` → `git push origin v0.3.18`.
5. Espera o Actions ficar verde e confere a Release.

---

## 8. Licenças (LGPL) — não tire isso dos pacotes

A DAW usa duas bibliotecas de código aberto sob a licença **LGPL-2.1**:

- **SoundTouch 2.3.2** — motor de pitch do AshTune45.
- **Shine** — codificador de MP3 embutido.

A licença LGPL permite distribuir o programa, mas exige que os avisos de
licença acompanhem o download. **Os 3 pacotes já incluem esses arquivos
automaticamente** (gerados pelo CMake/AppImage):

- `COPYING.SoundTouch.txt` e `COPYING.Shine.txt` dentro do ZIP/DMG/AppImage.

Não apague esses arquivos dos pacotes. Se um dia você mudar a versão de
alguma dessas bibliotecas, confira se o aviso continua lá.

---

## 9. Limites honestos (o que não foi validado aqui)

- **O binário de macOS é compilado pelo GitHub Actions, não nesta máquina.**
  Não há como compilar para Mac num PC com Linux/Windows (falta o Xcode e o
  SDK da Apple). O projeto foi preparado para isso (binário universal,
  deployment target 10.13, bundle ID `com.ashstudio45.ash45`), e o workflow
  foi revisado — mas o primeiro build de macOS que valer é o do Actions.
  Confira os logs dele na primeira tag.
- **O build da interface no Windows não foi revalidado aqui** (não há
  Windows/MSVC nesta máquina). Só os 37 testes do motor foram validados no
  Linux. Rode `build.bat tests` e `build.bat` no seu PC antes da primeira
  tag — se algo falhar no Windows, o log do Actions mostra onde.
- **O AppImage gerado localmente** (nesta máquina Ubuntu 24.04) precisa de
  glibc 2.38+ — roda no CachyOS/Arch e no Ubuntu 24.04+, mas pode não rodar
  em distros mais antigas. **O AppImage do GitHub Actions** é compilado no
  Ubuntu 22.04 (glibc 2.35) e roda em mais distros — prefira distribuir o
  da Release.
- **O servidor do SoundTouch (`surina.net`) falha com frequência.** O
  `CMakeLists.txt` já tem um espelho automático (Codeberg) que entra quando
  o oficial falha — no Windows, no Linux e no CI. Não precisa fazer nada.
- **O JUCE é baixado automaticamente** quando não está na pasta (no CI e em
  clones novos do repositório). Na sua máquina, a pasta `JUCE/` já existe e
  é usada direto.

---

## 10. Arquivos deste projeto que fazem tudo isso funcionar

| Arquivo | Para que serve |
|---|---|
| `build.bat` | Compila no Windows (app e testes) |
| `build.sh` | Compila no Linux (app e testes) |
| `launch.sh` | Compila se precisar e abre o app no Linux |
| `tools/make-appimage.sh` | Empacota o build Linux como AppImage |
| `packaging/ash45.desktop` + `packaging/ash45.png` | Ícone e atalho do AppImage |
| `.github/workflows/build.yml` | O robô do GitHub Actions (Windows + Linux + macOS) |
| `CMakeLists.txt` | Configuração de build: versão, macOS universal, empacotamento (CPack), runtime estático do Windows, espelho do SoundTouch |

Dúvidas na hora de publicar? Me chama que eu acompanho a primeira Release
com você.
