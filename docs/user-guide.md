# Guide utilisateur illustré

Ce guide concerne principalement l'interface e-paper S3 de la **v0.6.5**. Pour la version C3 sans écran, voir [les instructions du README](../README.md#variante-esp32-c3-supermini). Toutes les illustrations proviennent des fonctions de rendu C et des polices intégrées au firmware, en résolution native **200 × 200 pixels**. Les valeurs de batterie, les paramètres, les compteurs et les couples détectés sont des exemples. Après chaque action tactile sur l'écran e-paper, attendez la fin du rafraîchissement avant de continuer.

- Menu principal et retour : [navigation](#navigation)
- Déclenchement sur un CH / ID : [contrôle du flash](#single)
- Six paramètres et clavier numérique : [édition](#parameters)
- Préparation et cache des formes d'onde : [préparation](#preparation)
- Saisie directe de couples CH / ID : [ajout manuel](#manual)
- Détection d'émetteurs inconnus : [réception](#scan)
- Consultation, pagination et suppression : [couples enregistrés](#targets)
- Déclenchement de plusieurs CH / ID : [déclenchement groupé](#joint)
- Compteurs, arrêt, fin et relance : [état d'exécution](#execution)
- Batterie et rafraîchissement partiel : [écran](#display)
- Mise en veille et réveil par PWR : [alimentation](#power)
- Configuration série et export IQ : [console](#console)

**Remarque :** le firmware et les illustrations affichent actuellement des libellés en chinois. Leurs traductions sont données dans ce guide. Cette traduction documentaire ne change pas la langue de l'interface embarquée.

<a id="navigation"></a>

## Navigation entre les écrans

![Menu principal](images/home.png)

1. Au démarrage, l'appareil affiche le menu principal « 灯光控制 » (contrôle de l'éclairage).
2. Touchez « 引闪控制 » (contrôle du flash), en haut, pour préparer un déclenchement sur un seul couple CH / ID.
3. Touchez « 共同引闪 » (déclenchement groupé), en bas, pour recevoir des signaux et contrôler plusieurs couples.
4. Depuis une fonction, appuyez sur **PWR** pour revenir au menu principal. Une tâche d'émission ou de réception en cours est d'abord arrêtée.
5. En attente, les deux écrans de paramètres permettent également de revenir au menu en touchant le titre en haut à gauche.

Sur un écran de paramètres, **BOOT** lance la tâche ; en cours d'exécution, BOOT l'arrête. Depuis une fonction, **PWR** revient au menu principal ; depuis le menu, il met l'appareil en veille ; en veille, il le réveille.

<a id="single"></a>

## Contrôle du flash

**Réglage des paramètres**

![Paramètres de contrôle du flash](images/control.png)

**Exécution en cours**

![Compteur de déclenchements](images/running.png)

1. Configurez d'abord le canal, le groupe et l'ID sur le flash, par exemple CH08, groupe A et ID OFF.
2. Ouvrez « 引闪控制 » (contrôle du flash), réglez CH et ID pour correspondre au flash et choisissez avec Group le groupe dont la puissance doit être configurée.
3. Pour le premier essai, sélectionnez 1/128, 3 déclenchements, à 1 000 ms d'intervalle.
4. Attendez la fin de la préparation et l'indication « BOOT 开始 » (BOOT : démarrer), puis appuyez sur **BOOT**.
5. L'écran d'exécution indique le nombre de commandes émises, le nombre total prévu, la progression, l'intervalle et la puissance. CH / ID / Group sont indiqués en bas.

Si l'écran affiche « BOOT 准备 » (BOOT : préparer), appuyez d'abord sur BOOT pour lancer la préparation. Lorsque l'écran des paramètres est de nouveau affiché, appuyez une seconde fois pour démarrer.

Les trames TEST déclenchent les flashs ayant les mêmes CH et ID ; Group détermine le groupe dont la puissance est configurée. CH et ID doivent être réglés manuellement sur les flashs.

<a id="parameters"></a>

## Modification des paramètres

Touchez une carte de paramètre pour ouvrir son éditeur. La première saisie numérique remplace l'ancienne valeur ; « 退格 » efface le dernier chiffre et « 清空 » vide le champ. « 确认 » confirme et « 取消 » annule. Si la valeur est hors limites, le bouton de confirmation est désactivé.

### CH — Canal

Touchez « 频道 » (canal), saisissez un nombre de **1 à 32** puis confirmez. Il doit correspondre au canal du flash.

![Clavier numérique CH](images/editor.png)

### Group — Groupe

Touchez « 分组 » (groupe), choisissez **ALL** ou **A à E**, puis confirmez. ALL configure séparément la puissance des groupes A à E.

![Choix du groupe](images/group.png)

### ID — Identifiant radio

Touchez « 无线 ID » (ID radio), saisissez **1 à 99**, ou touchez « OFF » en bas à gauche pour désactiver l'ID, puis confirmez. Choisissez OFF pour les anciens flashs dépourvus d'ID.

![Édition de l'ID et bouton OFF](images/id.png)

### Puissance

Touchez « 功率 » (puissance), choisissez une valeur entre **1/128 et 1/1**, par diaphragmes entiers, puis confirmez.

![Choix de puissance](images/power.png)

### Nombre de déclenchements

Touchez « 次数 » (nombre), saisissez **1 à 999** puis confirmez. En mode groupé, ce nombre correspond au nombre de **cycles**.

![Édition du nombre de déclenchements](images/count.png)

### Intervalle

Touchez « 间隔 ms » (intervalle, en ms), saisissez **1 à 60 000** puis confirmez. Par exemple, 1000 demande un nouveau cycle toutes les secondes.

![Édition de l'intervalle](images/interval.png)

Les paramètres sont sauvegardés sur l'appareil. En mode groupé, vous pouvez modifier la puissance, le nombre de cycles, l'intervalle et Group ; les couples CH / ID proviennent de la liste enregistrée manuellement ou confirmée par réception.

L'intervalle est une consigne logicielle : la cadence réelle dépend aussi du recyclage des flashs, de la préparation RF et du nombre de couples.

<a id="preparation"></a>

## Préparation des paramètres et cache des formes d'onde

![Progression et opération courante](images/preparing.png)

1. Après modification et validation de CH, ID, Group ou puissance, l'appareil vérifie ou reconstruit le cache des formes d'onde.
2. Une fenêtre montre la progression et l'opération en cours : consultation du cache, suppression d'anciennes données, calcul des formes d'onde de puissance, enregistrement ou vérification.
3. Attendez la fermeture de la fenêtre et la réapparition de l'écran des paramètres, puis appuyez sur **BOOT**.

Les interactions tactiles et BOOT sont verrouillés pendant la préparation. Une modification limitée au nombre de déclenchements ou à l'intervalle peut réutiliser les formes d'onde existantes.

Une préparation du cache ou de la configuration des puissances s'affiche également avant le déclenchement groupé.

<a id="manual"></a>

## Ajouter manuellement un couple CH / ID

Si les CH / ID des flashs sont connus, créez directement leurs couples.

![Écran d'ajout manuel](images/manual.png)

1. Ouvrez « 共同引闪 » (déclenchement groupé), puis « 已存 N » (N couples enregistrés).
2. Dans la liste, touchez « 手动添加 » (ajout manuel).
3. Touchez « 频道 » (canal), saisissez **1 à 32** et confirmez.
4. Touchez « 无线 ID » (ID radio), saisissez **1 à 99** ou sélectionnez **OFF**, puis confirmez.
5. Touchez « 添加组合 » (ajouter le couple). Le message « 已保存，可继续添加 » signifie que l'ajout a réussi et que vous pouvez en saisir un autre.
6. Touchez « 返回组合列表 » (retour à la liste), vérifiez les couples, revenez au mode groupé, puis appuyez sur **BOOT**.

![Confirmation de l'ajout](images/manual-saved.png)

Les couples saisis et détectés partagent une même liste de **32 entrées maximum**. « 组合已存在 » signale un doublon CH / ID, « 组合已满 » indique une liste pleine. En cas d'échec de sauvegarde, l'appareil propose de réessayer ; l'entrée non sauvegardée n'est pas ajoutée.

![Message de doublon](images/manual-duplicate.png)

Le compteur d'identifications d'un couple ajouté manuellement commence à zéro et n'augmente qu'après confirmation par réception radio. « 取消 » annule le brouillon dans l'éditeur. Les couples ajoutés avec succès sont restaurés après redémarrage.

<a id="scan"></a>

## Recevoir les signaux d'un émetteur inconnu

**En attente de signal**

![Attente d'une émission](images/scan-empty.png)

**Couples détectés**

![Couples visibles pendant la réception](images/scan.png)

1. Dans le menu principal, ouvrez « 共同引闪 » (déclenchement groupé), puis « 接收信号 » (recevoir les signaux) en haut à gauche.
2. Déclenchez régulièrement TEST sur les émetteurs présents, un par un si possible pour identifier leur origine.
3. En haut, l'écran indique le canal actuellement exploré et le nombre de secondes restantes. Les couples CH / ID confirmés sont immédiatement affichés et sauvegardés.
4. Touchez « 停止接收 » (arrêter la réception) en bas ou appuyez sur **BOOT**. La session dure au maximum **120 secondes**.
5. Une fois la réception terminée, touchez « 返回共同引闪 » (retour au déclenchement groupé).

Le balayage couvre automatiquement les canaux **CH1 à CH32** et reconnaît ID OFF ou 1 à 99. La confirmation utilise deux fréquences d'échantillonnage et nécessite des émissions répétées ; un TEST isolé peut devoir être renouvelé.

Une réception réelle sur **CH14 / ID OFF**, en v0.6.3, a été confirmée après environ **10,6 s**. Le délai varie avec la cadence d'émission et l'environnement.

<a id="targets"></a>

## Consulter, parcourir et effacer les couples enregistrés

**Première page**

![Liste et bouton de suppression](images/targets.png)

**Page suivante**

![Deuxième page de la liste](images/targets-page2.png)

**Après effacement**

![Liste vide](images/targets-empty.png)

1. Sur l'écran groupé, touchez « 已存 N » (N couples enregistrés) en haut à droite pour ouvrir la liste.
2. Jusqu'à **4 couples** sont affichés par page. « 上页 » (page précédente) et « 下页 » (page suivante) permettent de naviguer. Le nombre à droite est le compteur cumulé d'identifications.
3. Chaque nouvelle confirmation d'un même CH / ID incrémente ce compteur. Jusqu'à **32 couples distincts** sont sauvegardés.
4. Après l'arrêt de la réception, « 清空 » (vider) en haut à droite supprime **immédiatement tous les couples**. Utilisez-le uniquement si vous souhaitez reconfigurer la liste.
5. Touchez « 返回共同引闪 » (retour au déclenchement groupé). Les couples sont sauvegardés et restent disponibles après redémarrage.

<a id="joint"></a>

## Déclenchement groupé

**Réglages du mode groupé**

![Paramètres du déclenchement groupé](images/joint.png)

**Cycles envoyés**

![Exécution des cycles](images/joint-running.png)

1. Ajoutez les couples manuellement ou recevez les signaux radio, puis vérifiez la liste « 已存 ».
2. Revenez à l'écran groupé et réglez la puissance, le nombre de cycles, l'intervalle et Group communs.
3. Appuyez sur **BOOT**. L'appareil prépare les formes d'onde, puis ouvre l'écran d'exécution.
4. À chaque cycle, il envoie successivement des commandes de déclenchement à **tous** les couples CH / ID enregistrés. L'écran montre le nombre de cycles envoyés et le nombre de couples.
5. Appuyez sur **BOOT** ou touchez « 停止 » (arrêter) pour annuler les cycles suivants.

Par exemple, avec **3 couples** enregistrés et un nombre de **10**, le programme tente **10 cycles** parcourant chacun les trois couples.

La radio étant unique, les commandes partent successivement et non simultanément. Le nombre de couples et le temps de préparation limitent l'intervalle minimal réalisable.

<a id="execution"></a>

## Arrêter, terminer et relancer

**Exécution en cours**

![Exécution et arrêt](images/running.png)

**Arrêt manuel**

![Écran après arrêt](images/stopped.png)

**Exécution terminée**

![Écran de fin](images/done.png)

1. Pendant l'exécution, appuyez sur **BOOT** ou touchez « 停止 / BOOT » en bas de l'écran pour annuler les envois suivants.
2. Après un arrêt manuel, l'écran indique « 已停止 » (arrêté) et le nombre de commandes déjà émises. En cas d'achèvement normal, « 执行完成 » (terminé) apparaît.
3. Touchez « 返回参数 » (retour aux paramètres) pour modifier la prochaine opération, ou appuyez sur **BOOT** pour relancer depuis le début.
4. Si une préparation est à nouveau demandée, attendez sa fin et le rafraîchissement de l'écran avant de redémarrer.

Les paramètres ne peuvent pas être modifiés pendant l'exécution. Une indication « 延迟 » (retard) signifie que l'intervalle demandé n'est pas tenable.

Aucun acquittement n'est reçu des flashs : les compteurs correspondent aux **commandes ou cycles envoyés**, pas aux éclairs effectivement émis.

### En cas d'échec de préparation

![Erreur de préparation et code](images/prepare-error.png)

Relevez le code affiché, touchez « 返回参数 » (retour aux paramètres), vérifiez les valeurs et relancez la préparation avec BOOT. La commande série `status` permet de consulter le dernier état de retour.

Le code `ERR 0x101` de l'illustration est un **exemple** : utilisez le code effectivement affiché par votre appareil pour le diagnostic.

<a id="display"></a>

## Batterie et rafraîchissement partiel

![Icône et pourcentage de batterie](images/home.png)

- L'angle supérieur droit affiche la batterie et un pourcentage estimé à partir de sa tension, **85 %** dans l'illustration.
- L'écran ne rafraîchit que les zones concernées lors des modifications de paramètres, de compteur ou de batterie. Attendez que l'affichage se stabilise après chaque interaction.
- L'estimation varie selon la charge et l'état de la batterie : elle fournit seulement une indication de l'autonomie restante.

<a id="power"></a>

## Veille et réveil avec PWR

**Menu après le réveil**

![Menu principal après réveil](images/home.png)

**Écran entièrement blanc en veille**

![Écran blanc en veille](images/sleep.png)

1. Depuis une page de fonction, appuyez puis relâchez **PWR** pour arrêter la tâche et revenir au menu. Toute modification en cours non confirmée est abandonnée.
2. Depuis le menu principal, appuyez puis relâchez **PWR** pour blanchir l'écran et entrer en **sommeil profond**.
3. Pendant la veille, appuyez à nouveau sur **PWR** pour réveiller l'appareil et revenir au menu. Les paramètres et couples enregistrés sont restaurés.
4. Un appui long ne déclenche qu'une seule action : relâchez puis réappuyez pour passer à l'étape suivante.

L'illustration de veille est entièrement blanche car elle est générée directement depuis l'état de veille du firmware. La batterie reste connectée pendant le sommeil profond.

<a id="console"></a>

## Console série et journaux IQ

**Configuration visible sur l'appareil**

![Paramètres affichés](images/control.png)

**Observation de la réception**

![État de réception](images/scan.png)

Connectez le port série USB de l'appareil et lancez `idf.py -p YOUR_PORT monitor` depuis l'environnement ESP-IDF, en remplaçant `YOUR_PORT` par le port réel.

Voici un exemple de configuration et de lancement :

```text
status
set ch 8
set group A
set id OFF
set power 1/128
set count 3
set interval 1000
prepare
stage
stop
```

Attendez la fin de chaque commande. Après `prepare`, attendez que l'appareil soit prêt avant d'envoyer `stage`. Les réglages peuvent être vérifiés depuis l'écran tactile de contrôle du flash.

- `status` : configuration, dernier code de retour, nombre d'échantillons et couples enregistrés.
- `plan` : plan d'émission RF courant.
- `scan` : balayage automatique en réception.
- `scan 14` : réception fixe sur CH14 pour un diagnostic ciblé.
- `stop` : demande d'arrêt de la tâche courante.
- `rx_dump` : arrêt du balayage, attente de l'inactivité et export des IQ conservées.
- `dryrun 1000` : affiche hors ligne l'ancien plan de deux TEST sur CH08 / ID OFF.
- `fire 1000` : exécute l'ancien diagnostic de deux TEST sur CH08 / ID OFF, à 1 000 ms d'intervalle.

Pour enregistrer le journal complet, fermez les autres moniteurs série puis exécutez à la racine du projet. Faites émettre des TEST par le véritable émetteur pendant l'acquisition :

```powershell
./tools/capture_rx_log.ps1 -Port COM5 -Seconds 60
```

L'outil lance la réception, l'arrête et exporte les IQ. Il affiche le chemin du journal en fin d'opération. Pour un canal fixe, ajoutez `-Channel 14`.

Les variantes multiplateformes et l'analyse hors ligne sont décrites dans [l'export des journaux](capture_rx_log.md).
