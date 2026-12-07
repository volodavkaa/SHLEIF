Scriptname SHLEIF_Menu extends SKI_ConfigBase

Int effectOption
String[] styles

Event OnConfigInit()
    ModName = MenuTitle()
EndEvent

String Function MenuTitle()
    Return "Swordwake"
EndFunction

Event OnConfigManagerReady(String eventName, String argument, Float number, Form sender)
    SKI_ConfigManager manager = sender as SKI_ConfigManager
    If manager && ModName != MenuTitle()
        ; SkyUI caches the registered name in older saves. Refresh only our entry.
        If manager.UnregisterMod(Self) == -2
            Return
        EndIf
        ModName = MenuTitle()
        Parent.OnConfigManagerReset(eventName, argument, number, sender)
    EndIf
    Parent.OnConfigManagerReady(eventName, argument, number, sender)
EndEvent

GlobalVariable Function EffectSetting()
    Return Game.GetFormFromFile(0x801, "SHLEIF.esp") as GlobalVariable
EndFunction

Int Function SelectedIndex()
    Float value = EffectSetting().GetValue()
    If value == 1 || value == 2
        Return value as Int
    EndIf
    Return 0
EndFunction

Event OnPageReset(String page)
    styles = new String[3]
    styles[0] = "$SHLEIF_Silver"
    styles[1] = "$SHLEIF_Ember"
    styles[2] = "$SHLEIF_Rime"
    SetCursorFillMode(TOP_TO_BOTTOM)
    effectOption = AddMenuOption("$SHLEIF_Effect", styles[SelectedIndex()])
EndEvent

Event OnOptionMenuOpen(Int option)
    If option == effectOption
        SetMenuDialogOptions(styles)
        SetMenuDialogStartIndex(SelectedIndex())
        SetMenuDialogDefaultIndex(0)
    EndIf
EndEvent

Event OnOptionMenuAccept(Int option, Int index)
    If option == effectOption && index >= 0 && index < styles.Length
        EffectSetting().SetValue(index)
        SetMenuOptionValue(option, styles[index])
    EndIf
EndEvent

Event OnOptionDefault(Int option)
    If option == effectOption
        EffectSetting().SetValue(0)
        SetMenuOptionValue(option, styles[0])
    EndIf
EndEvent

Event OnOptionHighlight(Int option)
    If option == effectOption
        SetInfoText("$SHLEIF_EffectHelp")
    EndIf
EndEvent
