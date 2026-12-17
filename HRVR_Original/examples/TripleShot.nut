// NumPad 0 on PC. Select TRIO on the VR arsenal wheel.
// The base pistol supplies its model, animations, sound and EP1 pool.
// One accepted shot spends one round for all three rays together.
local id=::dimoboxXR.addWeapon(1,96,"TRIO","Triple shot",{
    cap=10, wait=0.32, delay=1.6, damage=6.0,
    attack=function(ctx) {
        // The side rays roll with the controller. Secondary fire tightens
        // their spread. Return false here to cancel the entire burst.
        local side=ctx.right*(ctx.alt ? 0.012 : 0.045);
        ctx.bullet(ctx.dir-side);
        ctx.bullet();
        ctx.bullet(ctx.dir+side);
        return true;
    }
});
if (!id) ::print("Triple shot registration failed\n");
