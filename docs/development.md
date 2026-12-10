# Développement et publication

## Environnement de développement

La cible S3 utilise **ESP-IDF v5.5.5**. La variante C3 documente une compilation avec ESP-IDF 5.5.x (exemple 5.5.4). Voir les commandes C3 du README. Activez cet environnement, puis compilez selon le README principal.

Le conteneur de développement est basé sur une image de la même version. Il peut compiler le firmware ; la radio et l'écran e-paper nécessitent le matériel réel.

Les chemins du SDK et le port de l'appareil sont configurés localement par le développeur. Installez les dépendances des outils dans un environnement Python standard :

```sh
python -m pip install -r tools/requirements.txt
```

La compilation utilise les polices et formes d'onde déjà présentes dans le dépôt. Les dépendances Python supplémentaires ne sont nécessaires que pour les régénérer ou exécuter les tests.

## Tests

Les tests sur hôte Windows utilisent PowerShell, TinyCC natif pour Windows, Python et les dépendances ci-dessus. Téléchargez le compilateur Windows depuis [le projet TinyCC](https://bellard.org/tcc/), extrayez-le et indiquez le chemin de l'exécutable :

```powershell
./tools/test_stage_host.ps1 -Compiler C:/tools/tcc/tcc.exe
```

Ce script compile le véritable code C du protocole, du DSP, de l'interface, des caches et des files de réception. Il génère une DLL dans `artifacts/`, puis exécute les tests de régression Python. Le modèle de file Win32 utilise l'API Windows ; la suite complète doit donc être exécutée sous Windows.

Le total de **116 tests** correspond à l'environnement de développement v0.6.5. Si le dépôt de recherche externe facultatif n'a pas été récupéré, les tests comparatifs correspondants sont signalés `skipped`.

La variante C3 ajoute des tests C sur hôte de la console USB (attente et déconnexion) et des diagnostics JSON distants. Sans hôte USB, la console doit céder le CPU pour éviter le déclenchement du watchdog. Ces tests sont intégrés au script PowerShell ci-dessus. Pour les diagnostics de reconnexion Web :

```sh
node tests/test_web_diagnostics.js
```

Les champs JSON `reset`, `up`, `err`, `cmd_err` et `fault` indiquent respectivement la cause de réinitialisation, le temps de fonctionnement en millisecondes, l'erreur de tâche, l'erreur d'acceptation de commande et le défaut RF. Une reconnexion Web n'est considérée comme un redémarrage que si le temps de fonctionnement recule.

Vous pouvez vérifier les formes d'onde intégrées et la reproductibilité des images de l'interface :

```sh
python tools/verify_waveform.py
python tools/render_ui.py --check
```

L'outil de rendu utilise un compilateur C natif (GCC, Clang ou TinyCC). Voir [les instructions de génération des images](images/README.md).

Après la compilation ESP-IDF, exécutez également la vérification ELF du README pour vérifier la réservation de SRAM radio et l'intégration des formes d'onde.

## Répertoires et fichiers générés

- `sdkconfig.defaults` contient la configuration commune ; `sdkconfig` est généré localement par ESP-IDF.
- `build/`, `artifacts/`, les journaux, les caches Python et les copies de recherche locales sont ignorés par Git.
- Les formes d'onde `.bin` et `tests/fixtures/*.bin` sont des ressources indispensables et doivent être versionnées.
- Les anciens journaux de compilation à la racine ont été déplacés localement vers `artifacts/build-logs/`.
- Les images du README proviennent du rendu C actuel ; l'ancien prototype navigateur est conservé localement.
- Les anciennes validations conservent les chemins et informations de matériel d'origine pour assurer leur traçabilité. Les journaux bruts `artifacts/` et anciens binaires auxquels elles font référence ne sont pas inclus dans la publication.

## Publication sur GitHub

1. Depuis une copie propre des sources, exécutez la compilation, le contrôle ELF, les tests sur hôte et le contrôle de conformité des images.
2. Versionnez les sources, la configuration par défaut, les ressources requises, les illustrations et les licences tierces.
3. Vérifiez la cohérence entre la version de `CMakeLists.txt` et le périmètre de validation décrit dans le README.
4. Créez une version publiée (*release*) sur votre dépôt GitHub. Les pièces jointes binaires doivent inclure l'application, le chargeur de démarrage, la table des partitions, la version des sources et les empreintes SHA256.
5. Utilisez les adresses de flashage et paramètres issus de la compilation ESP-IDF. Les formes d'onde restent séparées dans les sources.

Pour créer une archive de code source respectant les exclusions Git, même avant l'initialisation d'un dépôt :

```sh
python tools/package_source.py
```

L'archive est créée sous `artifacts/Godox-S3-Trigger-v<version>-source.zip`. L'outil vérifie les fichiers à l'aide de métadonnées Git temporaires et s'assure que les formes d'onde, captures d'essai, polices et licences sont présentes. Il est conseillé d'extraire ensuite l'archive dans un dossier propre et de recompiler.

Le projet est sous **GPL-3.0-or-later**. Les polices, pilotes tiers et tables EPD conservent leurs licences et attributions propres. Le SDK et le PHY propriétaire sont fournis par l'installation ESP-IDF de l'utilisateur ; voir [les mentions tierces](../third_party/README.md).
