# Сверка кампании

Сравнил `chapterIds` в `app/src/main/cpp/campaign_progress.h` со списком в `main/gamesystem/player/user.nut:41–52` и целями `NextLevel` в слоях карт. Все 11 переходов совпадают. Последняя глава вызывает финал. Это статическая проверка, прохождение кампании от начала до конца не подтверждено.

Пути сценариев считаются от `HR_recovery/scripts/source/`, пути слоёв от `gameplay/levels/` внутри него. Названия взяты из `data/localisation_unicode/ru/original/checkpoints.uni` и `dlc1_checkpoints.uni`.

| Глава | Слой и строка | Цель |
|---|---|---|
| I. Первый контакт | `level2/michal.layer:4926` | `low3` |
| II. Сектор 6 | `low3/glowna_gameplay.layer:16893` | `low3b` |
| III. Погоня | `low3b/gameplay.layer:9745` | `low4` |
| IV. Базар | `low4/michal.layer:10373` | `level11` |
| V. Атлант | `level11/michalm.layer:16477` | `mid1` |
| VI. Под землей | `mid1/oio.layer:738` | `mid3` |
| VII. Госпиталь | `mid3/oio.layer:6826` | `dlc1_crusher` |
| VIII. Крушитель | `dlc1_crusher/mic.layer:6121` | `dlc1_junkyard` |
| IX. Свалка | `dlc1_junkyard/mic.layer:4633` | `dlc1_factory` |
| X. Станция | `dlc1_factory/game.layer:11223` | `dlc1_factory_inside` |
| XI. Завод | `dlc1_factory_inside/game.layer:11831` | `dlc1_boss_arena` |
| XII. Арена | `dlc1_boss_arena/story.layer:399–406` | `script_end_game_000` |

У «Погони» есть два объекта завершения. В `low3b/mic.layer:4518` указан `script_level_completed_001`, у которого задан `low4`. У `_000` цель отсутствует.

## Где проверить прохождение

- **Первый контакт.** В `level2/michal.layer:5496` находится нейтральный `concrete_mixer`. Он активируется из `level2/level.nut:248`. Его появление восстановлено, условий для перехода по его гибели не найдено.
- **Базар.** В `low4/michal.layer:5676–5696` у Cauldron есть основание, корпус, точки появления противников и обновление состояния. Требуют реализации и проверки поворот, разрушение десяти частей и связь с волнами противников. Последний триггер `trigger_014` на строках 16835–16849 вызывает завершение. Доступность выхода после боя не проверена.
- **Атлант.** Наиболее явная преграда. В `level11/atlas.layer:352` босс создан напрямую. Сигнал `ActivateBoss_Atlas` идёт из `level11/michalm.layer:16489`. Для перехода нужны запуск и финальные состояния ИИ из `main/gamesystem/gameobjects/ai/detailedtacticsboss/endfightbossatlas.nut:117` или `finalrechargbossatlas.nut:137`. В порте эти фазы отсутствуют. Отдельного триггера выхода не найдено.
- **Под землей и Госпиталь.** В `mid1/mic.layer:1828` задан проход большого робота, а в `mid3/oio.layer:7362` его бой через `spawnpoint_boss`. Не восстановлены фазы и действия в мире из `mid3/templates/creature/mid3_boss_building_robot.nut`. Завершение вызывают `fightbossbuildingrobot.nut:1024` в том же каталоге тактик ИИ и `trigger_038` в `mid3/oio.layer:9314`. Доступность триггера не проверена.
- **Арена.** В `dlc1_boss_arena/boss_ba_phase_2.layer:19` указан `jet_robot_arena`. Не реализован сам босс и не подтверждён переход от его гибели к открытию двери в `dlc1_boss_arena/templates/scripts/script_boss_jet_fight.nut:489`. За ней триггер `eol` вызывает завершение в `story.layer:273`. Восстановленные рядовые противники с именами `cyborg_boss_arena_1` и `levi_rocket_boss` эту логику не запускают.

При проверке каждой главы нужно дойти до выхода без ручного выбора следующей карты, сверить её идентификатор после загрузки и проверить сохранение после перезапуска. Для Арены нужно увидеть финал без повторного запуска главы.
