-- Only skip presentation. A disconnected device always uses the stock flow.
local installed
local function connected()
    return type(AreAnyBuzzersConnected)=='function' and AreAnyBuzzersConnected()
end
local function receivers()
    if not connected() then return 0 end
    if type(TwoSetsOfDevicesArePluggedIn)=='function' and TwoSetsOfDevicesArePluggedIn() then return 2 end
    return 1
end
Buzz.on('frontend.buzzers',function(seq)
    local begin, finish, warning = seq.Begin, seq.End, seq.DoEightPlayerWarningScreen
    if type(begin)~='function' or type(finish)~='function' or begin==installed then return end
    local skipped, first, warningOnly, initial, started, warned
    installed=function(...)
        initial=receivers()
        local two=initial==2
        started,warned=false,false
        first=Buzz.setting('first') and not Buzz.matches(two and 'two' or 'one','seen')
        skipped=false
        warningOnly=false
        if not first and initial>0 and Buzz.setting('basic') then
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
        started=seq.HasStarted==true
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
            if initial==2 and receivers()==2 and not first and (warningOnly or Buzz.setting('warning')) then
                Buzz.log('skip-warning')
                return
            end
            warning(...)
            warned=true
        end
    end
    seq.End=function(...)
        if skipped then
            skipped=false
            if receivers()==initial then
                EnableTRCBuzzerCheckerWithPausing(true)
                DisablePSButtonToPause()
                return
            end
            begin()
        end
        finish(...)
        -- Native End can yield while devices are being plugged in. Only
        -- record a stable setup whose instructions actually ran.
        if first and started and initial>0 and receivers()==initial and (initial==1 or warned) then
            Buzz.save(initial==2 and 'two' or 'one','seen')
        end
    end
end)
