-- Only skip presentation. A disconnected device always uses the stock flow.
local installed
local function connected()
    return type(AreAnyBuzzersConnected)=='function' and AreAnyBuzzersConnected()
end
Buzz.on('frontend.buzzers',function(seq)
    local begin, finish, warning = seq.Begin, seq.End, seq.DoEightPlayerWarningScreen
    if type(begin)~='function' or type(finish)~='function' or begin==installed then return end
    local skipped, first, warningOnly, two
    installed=function(...)
        two=type(TwoSetsOfDevicesArePluggedIn)=='function' and TwoSetsOfDevicesArePluggedIn()
        first=Buzz.setting('first') and not Buzz.matches(two and 'two' or 'one','seen')
        skipped=false
        warningOnly=false
        if not first and connected() and Buzz.setting('basic') then
            if (not two or Buzz.setting('warning')) and type(EnableTRCBuzzerCheckerWithPausing)=='function'
               and type(DisablePSButtonToPause)=='function' then
                skipped=true
                Buzz.log(two and 'skip-both' or 'skip-basic')
                return
            end
            -- Show the two-set diagram in the regular instruction slot.
            warningOnly=two and not Buzz.setting('warning') and type(seq.AddIconToWarningScreen)=='function' and Text and Text.SetTextString_Named
        end
        begin(...)
        if warningOnly and seq.HasStarted and seq.WarningTextB then
            Text.SetTextString_Named('TRCBuzzersPairing',seq.WarningTextB)
            SetTextTransition_FromToAlphaWithTimePeriod('Fade',0,1,0.2,seq.WarningTextA)
        end
    end
    seq.Begin=installed
    local icon=seq.AddIconToWarningScreen
    if icon then
        seq.AddIconToWarningScreen=function(name,...)
            if warningOnly then name='BQC_BUZZER_DIAGRAM_8P' end
            return icon(name,...)
        end
    end
    if warning then
        seq.DoEightPlayerWarningScreen=function(...)
            if not first and connected() and (warningOnly or Buzz.setting('warning')) then
                Buzz.log('skip-warning')
                return
            end
            return warning(...)
        end
    end
    seq.End=function(...)
        if skipped then
            skipped=false
            if connected() then
                EnableTRCBuzzerCheckerWithPausing(true)
                DisablePSButtonToPause()
                return
            end
            begin()
        end
        finish(...)
        if first and connected() then Buzz.save(two and 'two' or 'one','seen') end
    end
end)
