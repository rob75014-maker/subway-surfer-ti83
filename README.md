# SUBWAYS — Subway Surfer pour TI-83 Premium CE Python Edition

Ce dossier contient le projet C complet prêt à compiler avec la toolchain **CEdev**.

## 1. Prérequis sur votre PC
1. Installez **CEdev** (CE C/C++ Toolchain) : https://ce-programming.github.io/toolchain/
2. Vérifiez dans votre terminal que `cedev-config` et `make` sont bien disponibles dans le `PATH`.
3. Installez **TI-Connect CE** pour transférer les fichiers sur votre TI-83 Premium CE Python Edition.

## 2. Compiler le jeu en .8xp
Dans ce dossier, exécutez simplement :

```bash
make
```

CEdev exécute automatiquement `convimg` sur `src/gfx/convimg.yaml` pour convertir tous les sprites PNG en palette 8-bit, puis génère `bin/SUBWAYS.8xp`.

## 3. Transférer sur la TI-83 Premium CE Python Edition
1. Branchez votre calculatrice en USB et ouvrez **TI-Connect CE**.
2. Envoyez `bin/SUBWAYS.8xp` dans la mémoire de la calculatrice.
3. **Important** : Si ce n'est pas déjà fait, installez aussi les bibliothèques C CE (`clibs.8xg`, incluant `GRAPHX`, `KEYPADC` et `FILEIOC`) fournies avec CEdev / disponibles sur ce.dev.
4. Sur la calculatrice : lancez via un shell (Cesium) ou depuis le catalogue `Asm(prgmSUBWAYS)` (sur OS récent, utilisez Cesium ou arTIfiCE).

## 4. Contrôles et Sauvegarde AppVar
- **Flèches Gauche / Droite** : Changer de voie
- **Flèche Haut** : Sauter (amplifié avec les Super Baskets)
- **Flèche Bas** : Roulade / Descente rapide
- **Alpha** ou **9** : Activer le Hoverboard (bouclier anti-collision)
- **Touches 1 / 2 / 3** : Changer le skin 3D du personnage (Jake / Tricky / Fresh)
- **Touches 4 / 5 / 6** : Ralentir / Vitesse normale / Turbo (+)
- **Touche 7** : Alterner l'ambiance du ciel
- **Touche 8** : Changer l'angle de caméra 3D
- **2nde / Entrée** : Lancer ou reprendre la partie
- **Mode** : Pause sans afficher le menu (écran figé)
- **Annul (Clear)** : Pause avec paramètres & rappel des touches / Quitter
- **AppVar** : Les records sont sauvegardés automatiquement et archivés en Flash dans `SUBWAYS`.
