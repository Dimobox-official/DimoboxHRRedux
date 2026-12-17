// Standalone observer fixture. Only the mock game mutates these tables.
local bridge = ::dimoboxXR;
bridge.resetAchievements();
local initial = bridge.achievementSerial;
local profile = {
    qm_ProfileName = "A",
    qm_ProfileAchievements = { previous = 1, tier = 1 },
    qm_ProfileAchievementsStars = { tier = 1 }
};
local stats = { AchievementsUnlocked = { previous = 1, tier = 1 } };
local area = { qm_WarmupInProgress = false, GetPlayerStatistics = function() : (stats) { return stats; } };
local user = {
    profile = profile,
    GetProfile = function() { return profile; },
    qm_Achievements = [
        { qm_Id = "previous", qm_Name = "ach_n_all_achievements", qm_UseStars = false },
        { qm_Id = "tier", qm_Name = "Ach_N_Finish_Game_Normal", qm_UseStars = true },
        { qm_Id = "new", qm_Name = "ach_n_finish_game_normal_dlc1", qm_UseStars = false },
        { qm_Id = "sync", qm_Name = "ach_n_level_no_death_normal", qm_UseStars = false }
    ]
};
local world = {
    area = area, user = user,
    GetArea = function() { return area; },
    GetUser = function() { return user; }
};
local check = function(t, serial, key = 0, stars = 0) : (world,bridge,initial) {
    bridge.observeAchievements(world,t);
    assert(bridge.achievementSerial == initial + serial);
    assert(bridge.achievementIndex == key && bridge.achievementStars == stars);
};
check(1.0,0);
check(1.2,0);
profile.qm_ProfileAchievements.sync <- 1; // profile-only synchronization
profile.qm_ProfileAchievementsStars.previous <- 3; // no tiers for this one
check(1.4,0);
profile.qm_ProfileAchievementsStars.tier = 2;
profile.qm_ProfileAchievements["new"] <- 1;
stats.AchievementsUnlocked["new"] <- 1;
check(1.41,0); // ten scans per second at most
check(1.6,1,19518898,2);
check(3.0,1,19518898,2);
check(4.7,2,31176995);
check(8.0,2);
// A transient downgrade must not replay an old tier when restored.
profile.qm_ProfileAchievementsStars.tier = 1;
check(8.2,2);
profile.qm_ProfileAchievementsStars.tier = 2;
check(8.4,2);
profile.qm_ProfileAchievementsStars.tier = 3;
check(8.6,3,19518898,3);
bridge.resetAchievements();
check(9.0,3);
// Reusing the profile instance with fresh tables is also a profile load.
profile.qm_ProfileAchievements = {};
check(9.2,3);
profile.qm_ProfileAchievements = { previous = 1, tier = 1 };
check(9.4,3);
user.profile = clone profile;
user.profile.qm_ProfileName = "B";
user.profile.qm_ProfileAchievements["new"] <- 1;
check(9.6,3);
area.qm_WarmupInProgress = true;
check(9.8,3);
area.qm_WarmupInProgress = false;
stats.AchievementsUnlocked = { sync = 1 };
profile.qm_ProfileAchievements.sync <- 1;
check(10.0,3);
check(0.1,3); // clock rewind
world.area = null;
check(0.4,3);
world.area = { qm_WarmupInProgress = false }; // no statistics yet
check(0.6,3);
world.area = area;
check(0.8,3);
assert(bridge.achievementState != null);
assert(stats.AchievementsUnlocked.len() == 1 && profile.qm_ProfileAchievements.len() == 4);
assert(profile.qm_ProfileAchievementsStars.tier == 3 && user.qm_Achievements.len() == 4);
bridge.resetAchievements();
::print("XR achievements passed: baseline, tiers, burst, sync, profile and map changes\n");
