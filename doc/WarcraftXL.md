# Démarrage du moteur depuis WarcraftXL

La cible est le client enUS 3.3.5a, build 12340, configuré pour `127.0.0.1:3724`. Le jeu reste en 32 bits. Les bibliothèques de simulation et SQLite restent dans le processus natif 64 bits `RSC.Runtime`.

## Prérequis

Utiliser une copie de travail où [WarcraftXL](https://github.com/WarcraftXL/core/releases/tag/v1.1.276) est déjà opérationnel. Laisser le client d’origine intact. Le [Hub](https://github.com/WarcraftXL/wxl-hub/blob/884a0da7c797369bd4c025e3746b4c128be18fdf/core/game/launch.lua) peut servir à sélectionner et lancer cette copie. Son [contrôle du client](https://github.com/WarcraftXL/wxl-hub/blob/884a0da7c797369bd4c025e3746b4c128be18fdf/core/game/client.lua) vérifie séparément la préparation de l’exécutable et la présence du cœur.

Le [chargeur d’extensions](https://github.com/WarcraftXL/core/blob/f39aa1c9f2020d0968def3de895283cf0412e7cd/src/runtime/Extensions.cpp) cherche `Extensions/RSCClient/RSCClient.dll` à partir du dossier courant. Lancer le jeu depuis le dossier de son exécutable. L’extension utilise uniquement [l’interface publique v1](https://github.com/WarcraftXL/core/blob/f39aa1c9f2020d0968def3de895283cf0412e7cd/include/wxl/PluginApi.h). `WXL_Query` décrit le module. `WXL_Load` vérifie le profil local et demande le démarrage une seule fois. La fermeture du jeu est détectée par `RSC.Runtime --client-pid`.

## Compiler l’extension séparément

Depuis la racine du dépôt sous Windows avec Visual Studio 2022, utiliser les commandes suivantes.

```powershell
cmake -S src/client/WarcraftXL -B build-wxl-client -G "Visual Studio 17 2022" -A Win32
cmake --build build-wxl-client --config Release
cmake --install build-wxl-client --config Release --prefix build-wxl-client/stage
```

Sous macOS ARM64, utiliser CMake, Ninja et LLVM. CMake détecte `llvm-rc` dans les emplacements habituels de Homebrew. Si Zig 0.14.1 est absent du PATH, l’installer une fois depuis la racine du dépôt dans le dossier local ignoré par Git.

```sh
python3 -m pip install --only-binary=:all: --no-deps --target "$PWD/build-wxl-tools" ziglang==0.14.1
```

Conserver `build-wxl-tools` entre les compilations. Les commandes suivantes produisent la DLL et le programme de test Win32. Le chaînage avec `&&` empêche la réinstallation d’une ancienne DLL si une étape échoue.

```sh
cmake --fresh -S src/client/WarcraftXL -B build-wxl-client -G Ninja \
  -DCMAKE_BUILD_TYPE=Release --toolchain "$PWD/src/client/WarcraftXL/Win32-Zig.cmake" &&
cmake --build build-wxl-client --target RSCClientTest &&
cmake --install build-wxl-client --prefix build-wxl-client/stage
```

CMake télécharge uniquement l’en-tête du cœur à la révision fixée et vérifie son empreinte. Pour compiler hors ligne, préciser `-DWXL_INCLUDE_DIR=<dossier contenant wxl/PluginApi.h>`. Le répertoire de préparation contient le sous-dossier `Extensions/RSCClient` à placer dans la copie de travail une fois WarcraftXL validé.

## Démarrer

**Windows.** Définir `RSC_RUNTIME_HOME` dans l’environnement du jeu avec le chemin absolu du dossier contenant `RSC.Runtime.exe`, par exemple `C:\SoloCraft`. Ce dossier sert aussi de répertoire de travail pour la configuration et les données. Le module lance cet exécutable avec le PID Windows du jeu. Le Hub peut être fermé après le lancement.

**macOS avec Whisky.** Le moteur ARM64 doit être compilé dans `build-warcraftxl`. Utiliser la bouteille RSC ou indiquer son chemin dans `RSC_WINEPREFIX`. Depuis la racine, lancer en arrière-plan avec `RSC_CLIENT="/chemin/vers/la/copie/Wow.exe" Tools/Mac/run.sh --background`. Le script passe un dossier de session temporaire à Wine via son lecteur Z. Quand la DLL est présente, le script attend sa demande pendant 60 secondes au maximum. Il transmet au moteur le PID macOS de Wine. Le PID Windows du jeu est propre à Wine. Pour le client intact sans extension, le script démarre lui-même le moteur après avoir lancé Wine et le signale dans le terminal.

Dans les deux cas, attendre que le royaume soit disponible avant de se connecter. L’extension ne bloque pas l’écran de connexion pendant le chargement du monde. Le message de démarrage de l’extension confirme uniquement l’envoi de la demande. Le message `RSC.Runtime ready` du moteur indique que les deux ports sont ouverts.

## Vérification sans lancer le véritable client

Utiliser une bouteille Whisky de test initialisée et une installation locale contenant les données SQLite et le terrain. Le test utilise des copies temporaires, des ports libres et un programme Win32 de substitution qui charge la DLL par son interface publique.

```sh
RSC_TEST_BOTTLE="/chemin/vers/la/bouteille/de/test" \
RSC_BIN="$PWD/build-warcraftxl/bin/Release/bin" \
python3 -B -m unittest discover -s Tools/Migration -v
```

La validation couvre le refus d’un royaume distant, le passage du PID à un processus Windows de substitution, l’ouverture des deux ports par le moteur macOS puis son arrêt à la fermeture du programme de test. Le chargement dans le vrai client avec WarcraftXL et le moteur Windows x64 restent à vérifier.
