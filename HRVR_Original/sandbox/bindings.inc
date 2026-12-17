// mapKey belongs to the Windows implementation of the port.
int dimoboxWeaponKey(int key) {
    static const char* names[]={"pistol","357","smg1","ar2","shotgun","crossbow","rpg","grenade",
                                "crowbar","physcannon","bugbait","stunstick","slam"};
    static constexpr int defaults[]={'3','4','5','6','7','8','9','0',VK_OEM_MINUS,VK_OEM_PLUS,VK_OEM_4,VK_OEM_6,VK_OEM_5};
    static int keys[13]{};
    static bool loaded=false;
    if(!loaded){
        for(int i=0;i<13;++i) {
            int vk=GetPrivateProfileIntA("Keys",names[i],defaults[i],"..\\Mods.ini");
            keys[i]=mapKey((vk>=8&&vk<255)?vk:defaults[i],0);
        }
        loaded=true;
    }
    for(int i=0;i<13;++i)if(keys[i] && keys[i]==key)return i;
    return -1;
}
