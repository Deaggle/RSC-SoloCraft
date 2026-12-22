# Démarrage du moteur depuis WarcraftXL

La cible est le client enUS 3.3.5a, build 12340, configuré pour `127.0.0.1:3724`. Le jeu reste en 32 bits. Les bibliothèques de simulation et SQLite restent dans le processus natif 64 bits `RSC.Runtime`.

## Prérequis

Conserver `local/client/` intact et utiliser une copie indépendante dans `local/client-wxl/`. Ces deux dossiers sont ignorés par Git. Sur la copie, installer [WarcraftXL](https://github.com/WarcraftXL/core/releases/tag/v1.1.276) v1.1.276. La copie locale a été préparée avec `wxl-patcher.exe` de cette version. Il a conservé `Wow.exe.orig`, ajouté le chargement de `WarcraftXL.dll` et appliqué les deux scripts fournis, `glue-unlock` et `named-patch-archives`. Le [Hub](https://github.com/WarcraftXL/wxl-hub/blob/884a0da7c797369bd4c025e3746b4c128be18fdf/core/game/launch.lua) peut servir à sélectionner et lancer cette copie. Son [contrôle du client](https://github.com/WarcraftXL/wxl-hub/blob/884a0da7c797369bd4c025e3746b4c128be18fdf/core/game/client.lua) vérifie séparément la préparation de l’exécutable et la présence du cœur.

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

CMake télécharge uniquement l’en-tête du cœur à la révision fixée et vérifie son empreinte. Pour compiler hors ligne, préciser `-DWXL_INCLUDE_DIR=<dossier contenant wxl/PluginApi.h>`. Après chaque compilation réussie, fermer le jeu puis déployer la DLL dans la copie préparée.

```sh
mkdir -p local/client-wxl/Extensions/RSCClient &&
cp build-wxl-client/stage/Extensions/RSCClient/RSCClient.dll local/client-wxl/Extensions/RSCClient/
```

## Démarrer

**Windows.** Définir `RSC_RUNTIME_HOME` dans l’environnement du jeu avec le chemin absolu du dossier contenant `RSC.Runtime.exe`, par exemple `C:\SoloCraft`. Ce dossier sert aussi de répertoire de travail pour la configuration et les données. Le module lance cet exécutable avec le PID Windows du jeu. Le Hub peut être fermé après le lancement.

**macOS avec Whisky.** Le moteur ARM64 doit être compilé dans `build-warcraftxl`. Utiliser la bouteille RSC ou indiquer son chemin dans `RSC_WINEPREFIX`. Depuis la racine du dépôt, lancer la copie sans ouvrir le Hub.

```sh
./Tools/Mac/run.sh --warcraftxl
```

Le script vérifie la présence du cœur et de l’extension avant de lancer Wine. Il transmet à l’extension un dossier temporaire via le lecteur Z et attend sa demande pendant 60 secondes au maximum. Il donne ensuite au moteur le PID macOS de Wine pour détecter la fermeture du jeu. Le journal `local/client-wxl/Logs/wxl-core.log` doit contenir `extensions: loaded 'RSCClient' v1` et `RSCClient: Requested the native macOS runtime`.

Sans option, `./Tools/Mac/run.sh` lance par défaut le client d’origine et démarre lui-même le moteur. `RSC_CLIENT` permet de choisir un autre exécutable quand `--warcraftxl` est absent. Les deux modes utilisent les mêmes sauvegardes par défaut. Pour les tests de la copie, utiliser `./Tools/Mac/run.sh --background --warcraftxl -c <configuration de test>` avec des bases séparées.

Dans les deux cas, attendre que le royaume soit disponible avant de se connecter. L’extension ne bloque pas l’écran de connexion pendant le chargement du monde. Le message de démarrage de l’extension confirme uniquement l’envoi de la demande. Le message `RSC.Runtime ready` du moteur indique que les deux ports sont ouverts.

## Vérification sans lancer le véritable client

Utiliser une bouteille Whisky de test initialisée et une installation locale contenant les données SQLite et le terrain. Le test utilise des copies temporaires, des ports libres et un programme Win32 de substitution qui charge la DLL par son interface publique.

```sh
RSC_TEST_BOTTLE="/chemin/vers/la/bouteille/de/test" \
RSC_BIN="$PWD/build-warcraftxl/bin/Release/bin" \
python3 -B -m unittest discover -s Tools/Migration -v
```

La validation couvre le refus d’un royaume distant, le passage du PID à un processus Windows de substitution, l’ouverture des deux ports par le moteur macOS puis son arrêt à la fermeture du programme de test.

Un essai distinct avec le véritable client sous Whisky, une bouteille temporaire et des copies des bases a confirmé le chargement de `RSCClient`, la demande de démarrage, l’ouverture des ports 3724 et 8085 puis leur fermeture à la sortie du jeu. Cet essai ne couvre ni la connexion d’un personnage au monde ni le moteur Windows x64.
