// Input arrives from GRE's viewport. Respect the active X-Ray receiver
// (menus, inventory, dialogs and actor) and release keys on focus loss.
if(GammaPlayActive){
    if(cbStack.empty())return;
    GammaPlay::Input in{};
    GammaPlayActive->input(GammaPlayActive->self,&in);
    // GRE submits a complete snapshot. F has a lower scan code than
    // left Shift, so publish modifiers before dispatching any action.
    bool previous[COUNT_KB_BUTTONS]{};
    for(int k=1;k<COUNT_KB_BUTTONS;k++){
        previous[k]=KBState[k]!=0;
        KBState[k]=in.keys[k]?0x80:0;
    }
    for(int k=1;k<COUNT_KB_BUTTONS&&!cbStack.empty();k++){
        const bool was=previous[k],down=in.keys[k]!=0;
        if(down&&!was)cbStack.back()->IR_OnKeyboardPress(k);
        if(!down&&was)cbStack.back()->IR_OnKeyboardRelease(k);
        if(down&&was)cbStack.back()->IR_OnKeyboardHold(k);
    }
    for(int b=0;b<3&&!cbStack.empty();b++){
        const bool was=mouseState[b]!=0,down=(in.buttons&(1u<<b))!=0;
        mouseState[b]=down;
        if(down&&!was)cbStack.back()->IR_OnMousePress(b);
        if(!down&&was)cbStack.back()->IR_OnMouseRelease(b);
        if(down&&was)cbStack.back()->IR_OnMouseHold(b);
    }
    if(!cbStack.empty()&&(in.dx||in.dy))cbStack.back()->IR_OnMouseMove(in.dx,in.dy);
    if(!cbStack.empty()&&in.wheel)cbStack.back()->IR_OnMouseWheel(in.wheel);
    return;
}
