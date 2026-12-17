// Read-only observer of QUser.AchievementUnlocked. Redux still owns all
// checks, profile changes, sound, Animatix messages and platform callbacks.
xr.achievementSerial <- 0;
xr.achievementIndex <- 0;
xr.achievementStars <- 0;
xr.achievementState <- null;
xr.achievementScan <- -1.0;

xr.resetAchievements <- function()
{
    achievementState = null;
    achievementIndex = achievementStars = 0;
    achievementScan = -1.0;
};

// Numeric wire key for the game's localization token, independent of order
// and language. Multiplication stays in signed 32-bit range in Squirrel 2.
xr.achievementKey <- function(name)
{
    if (typeof name != "string" || name.len() == 0 || name.len() > 128) return 0;
    local h = 0;
    foreach (c in name.tolower()) h = (h * 31 + c) & 0x03ffffff;
    return h ? h : 1;
};

xr.observeAchievements <- function(world, now)
{
    if (now < achievementScan) resetAchievements();
    if (achievementScan >= 0.0 && now - achievementScan < 0.10) return;
    achievementScan = now;
    try
    {
        local area = world.GetArea(), user = world.GetUser();
        if (!area || area.qm_WarmupInProgress || !user || !("qm_Achievements" in user) ||
            !("GetPlayerStatistics" in area))
        {
            if (achievementState) resetAchievements();
            return;
        }
        local profile = user.GetProfile(), list = user.qm_Achievements;
        local stats = area.GetPlayerStatistics();
        if (!profile || !list || !stats || !("AchievementsUnlocked" in stats))
        {
            if (achievementState) resetAchievements();
            return;
        }
        local flags = profile.qm_ProfileAchievements, tiers = profile.qm_ProfileAchievementsStars;
        local awards = stats.AchievementsUnlocked;
        local state = achievementState;
        // Profile.Load and ClearProgressData can replace just the underlying
        // tables. Take a new baseline even when the owner instance survives.
        if (!state || state.area != area || state.profile != profile || state.name != profile.qm_ProfileName ||
            state.flags != flags || state.tiers != tiers || state.awards != awards || state.list != list)
        {
            achievementIndex = achievementStars = 0;
            achievementState = state = {
                area = area.weakref(), profile = profile.weakref(), name = profile.qm_ProfileName,
                flags = flags.weakref(), tiers = tiers.weakref(), awards = awards.weakref(),
                list = list.weakref(), seen = {}, pending = [], until = now
            };
        }
        // Retail has 55 definitions. Bound work for custom registries too.
        for (local i = 0; i < list.len() && i < 128; i++)
        {
            local a = list[i], id = a.qm_Id;
            local rank = -1;
            if (id in flags && flags[id] == 1)
            {
                rank = 0;
                if (a.qm_UseStars && id in tiers && tiers[id] > 0)
                    rank = tiers[id] >= 3 ? 3 : tiers[id].tointeger();
            }
            if (!(id in state.seen))
            {
                if (state.seen.len() < 128) state.seen[id] <- rank;
                continue;
            }
            if (rank <= state.seen[id]) continue;
            state.seen[id] = rank;
            // Profile sync alone is not an unlock in the current level.
            if (!(id in awards) || awards[id] != 1 || state.pending.len() >= 128) continue;
            local key = achievementKey(a.qm_Name);
            if (key) state.pending.push({ key = key, stars = rank });
        }
        if (now < state.until) return;
        achievementIndex = achievementStars = 0;
        if (state.pending.len())
        {
            local event = state.pending[0];
            state.pending.remove(0);
            achievementIndex = event.key;
            achievementStars = event.stars;
            achievementSerial = achievementSerial >= 2147483647 ? 1 : achievementSerial + 1;
            state.until = now + 3.0;
        }
    }
    catch (e)
    {
        // Never allow optional UI data to interrupt controller processing.
        resetAchievements();
        achievementScan = now;
        if ("noticeWarned" in this) noticeWarned = true;
    }
};
