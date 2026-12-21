// GRE owns the OS message queue, clock and lifetime. Yield only after
// on_idle has joined the secondary frame jobs. No gameplay runs between ticks.
if(auto *host=GammaPlayActive){
    host->owner=GetCurrentThreadId();
    bool closing=false;
    while(!host->exiting){
        host->residents=nullptr;host->script=nullptr;host->body=nullptr;host->dynamics=nullptr;host->entity=nullptr;
        host->controller=nullptr;host->rig=nullptr;host->waterAt=nullptr;
        host->identity=nullptr;host->resolve=nullptr;host->objects=nullptr;
        using Phase=GammaPlay::WorldPhase;
        // Leave at the same join point as shutdown, with the XR core and
        // render device alive. While the GRE menu runs, no level tick runs.
        if(host->world==Phase::Leave){
            Engine.Event.Defer("KERNEL:disconnect");
            Engine.Event.OnFrame();
            if(g_pGameLevel||!g_loading_events.empty()){
                Msg("! GRE world: incomplete disconnect");
                host->exiting=1;
                break;
            }
            host->drawLevel12=nullptr;host->horizon=nullptr;
            host->world=Phase::Menu;
            Msg("* GRE world: level released frame=%u",dwFrame);
            host->finishStep(host->self);
        }
        if(host->world==Phase::Menu){
            if(host->stopping(host->self)){
                Engine.Event.Defer("KERNEL:quit");
                Engine.Event.OnFrame();
                break;
            }
            host->finishStep(host->self);
            continue;
        }
        if(host->world==Phase::Start){
            host->world=Phase::Running;
            char server[64];
            if(*host->checkpoint){
                sprintf_s(server,"%s/single/alife/load",host->checkpoint);
                Msg("* GRE world: checkpoint frame=%u",dwFrame);
                host->checkpoint[0]=0;
            }else{
                strcpy_s(server,"all/single/alife/new");
                Msg("* GRE world: new game frame=%u",dwFrame);
            }
            Engine.Event.Defer("KERNEL:start",u64(xr_strdup(server)),u64(xr_strdup("localhost")));
        }
        if(!closing && host->stopping(host->self) && g_loading_events.empty()){
            closing=true;
            Engine.Event.Defer("KERNEL:disconnect");
            Engine.Event.Defer("KERNEL:quit");
        }
        on_idle();
        host->gameFrame=dwFrame;
        host->gameTime=dwTimeGlobal;
        if(!host->exiting&&!host->stopping(host->self))host->finishStep(host->self);
    }
    return;
}
