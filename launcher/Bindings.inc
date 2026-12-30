// A separate draft makes cancel and restore safe even when the main window
// refreshes after a screen change or an asynchronous preflight.
-(void)bindingPage{
    [self nav:LW(@"取消",@"Cancel") icon:@"chevron.left" style:Back rect:frame(margin-1,49,85,36) page:_returnPage];
    label(_canvas,LW(@"键位设置",@"Key Bindings"),139,42,186,48,20,NSFontWeightSemibold);
    BOOL padOnly=[self v:@"input"]==2;
    auto top=label(_canvas,padOnly?LW(@"仅手柄模式下不使用键盘映射",@"Key bindings are off in controller-only mode."):LW(@"键盘映射  ·  手柄按键保持原样",@"Keyboard only  ·  Controller buttons stay the same"),360,47,452,40,13,NSFontWeightMedium,padOnly?0xffbf7b:muted);
    top.alignment=NSTextAlignmentRight;
    stripe(_canvas,99);
    auto groups=@[LW(@"移动与视角",@"Movement & Camera"),LW(@"动作与扳机",@"Actions & Triggers"),LW(@"摇杆、菜单与十字键",@"Sticks, Menu & D-Pad")];
    auto glyphs=@[@"move.3d",@"gamecontroller",@"dpad"];
    for(NSUInteger c=0;c<3;c++){
        CGFloat x=margin+c*268;
        if(c)fillSeparator(_canvas,x-13,118,297);
        icon(_canvas,glyphs[c],x-4,128,14);
        label(_canvas,groups[c],x+24,114,212,28,14,NSFontWeightSemibold,aqua);
        for(NSUInteger j=0;j<8;j++){
            NSUInteger i=c*8+j;
            NSString *action=keys::actions()[i], *token=_draft[action];
            BOOL current=[action isEqual:_capture], changed=![token isEqual:keys::defaults()[action]];
            CGFloat y=160+j*34;
            label(_canvas,keys::title(action),x,y-14,145,28,13,NSFontWeightMedium,current||changed?aqua:white);
            auto b=[self button:current?LW(@"按下新键",@"Press a key"):keys::label(token) glyph:nil style:current?Accent:Soft
                       rect:frame(x+148,y-14.5,94,29) action:@selector(listenForKey:)];
            b.tag=i;b.identifier=[@"bind." stringByAppendingString:action];
            [b setAccessibilityLabel:[NSString stringWithFormat:LW(@"%@，%@",@"%@, %@"),keys::title(action),b.title]];
            auto secondary=keys::alternate(_draft,action);
            b.toolTip=secondary?[NSString stringWithFormat:LW(@"另可使用 %@。点击修改主键。",@"Also available on %@. Click to change the primary key."),keys::label(secondary)]:LW(@"点击修改主键",@"Click to change the primary key");
        }
    }
    stripe(_canvas,426);
    NSString *tip=_bindingError?:(_capture?[NSString stringWithFormat:LW(@"正在设置「%@」。按新键，或按 Esc 取消。",@"Press a new key for “%@” or press Esc to cancel."),keys::title(_capture)]:
        LW(@"点击键帽，再按一个键或 Shift 组合键。F7、F8 和 Esc 保留给菜单。",@"Click a key, then press a new key with or without Shift. F7, F8 and Esc are reserved for menus."));
    auto help=label(_canvas,tip,margin,434,_conflict?627:inner,34,12.5,NSFontWeightMedium,_bindingError?0xffbf7b:_capture?aqua:muted);
    help.toolTip=tip;
    if(_conflict)[self button:LW(@"交换键位",@"Swap Keys") glyph:@"arrow.left.arrow.right" style:Soft rect:frame(681,434,131,33) action:@selector(swapKeys:)];
    stripe(_canvas,478);
    [self button:LW(@"恢复默认键位",@"Reset Keys") glyph:@"arrow.counterclockwise" style:Plain rect:frame(22,497,141,37) action:@selector(resetBindings:)];
    auto save=[self button:LW(@"保存键位",@"Save Changes") glyph:@"checkmark" style:Soft rect:frame(671,495,141,39) action:@selector(saveBindings:)];
    save.enabled=!_capture;
}
-(void)stopCapture{
    _capture=nil;_conflict=nil;_bindingError=nil;
}
-(void)listenForKey:(Button*)sender{
    NSString *action=keys::actions()[sender.tag];
    BOOL stop=[_capture isEqual:action];
    [self stopCapture];
    if(!stop)_capture=action;
    [self refresh];
}
-(void)resetBindings:(id)sender{
    [self stopCapture];_draft=[keys::defaults() mutableCopy];[self refresh];
}
-(void)swapKeys:(id)sender{
    if(!_capture||!_conflict)return;
    NSString *prior=_draft[_capture];
    _draft[_capture]=_draft[_conflict];_draft[_conflict]=prior;
    [self stopCapture];[self refresh];
}
-(void)saveBindings:(id)sender{
    if(_capture||_page!=Bindings)return;
    _bindings=keys::normalized(_draft);
    if(!_testing)[prefs() setObject:_bindings forKey:@"KeyboardBindings"];
    [self showPage:_returnPage];[self notice:LW(@"键位已保存，下次启动游戏时生效",@"Keys saved. Changes apply next time you start the game.")];
}
-(BOOL)bindingInput:(NSEvent*)event{
    if(event.isARepeat)return YES;
    if(event.keyCode==53){
        if(_capture){[self stopCapture];[self refresh];}
        else [self showPage:_returnPage];
        return YES;
    }
    if(!_capture)return event.keyCode==98||event.keyCode==100;
    _conflict=nil;
    if(event.modifierFlags & (NSEventModifierFlagCommand|NSEventModifierFlagControl|NSEventModifierFlagOption)){
        _bindingError=LW(@"支持单个按键或 Shift 组合键。按 Esc 取消。",@"Press a single key with or without Shift. Press Esc to cancel.");
    }else{
        auto key=keys::fromKeyCode(event.keyCode,(event.modifierFlags & NSEventModifierFlagShift)!=0);
        _bindingError=keys::assign(_draft,_capture,key);
        if(!_bindingError)[self stopCapture];
        else if(key){
            _conflict=[_draft allKeysForObject:key].firstObject;
            if(_conflict)_bindingError=[NSString stringWithFormat:LW(@"%@ 已用于「%@」。可以交换键位，或再按一个键。",@"%@ is assigned to “%@”. Swap keys or press another key."),keys::label(key),keys::title(_conflict)];
        }
    }
    [self refresh];return YES;
}
-(void)windowDidResignKey:(NSNotification*)notification{
    if(_page==Bindings&&_capture){[self stopCapture];[self refresh];}
}
