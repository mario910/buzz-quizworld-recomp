-- The native picker yields. Keep its call outside any protected callback.
local installed
Buzz.on('frontend.locale',function()
    local picker=DoFlagSelectScreen
    if type(picker)~='function' or picker==installed then return end
    installed=function(options,initial,...)
        local saved
        for index,row in ipairs(options) do
            local code=row[2]
            if type(code)=='string' then
                Buzz.choice('locale',code)
                if Buzz.matches('locale',code) then saved=index end
            end
        end
        if saved and not Buzz.setting('ask') then
            Buzz.log('restore/'..options[saved][2])
            return saved
        end
        local selected=picker(options,saved or initial,...)
        local row=options[selected]
        if row and type(row[2])=='string' then
            if Buzz.save('locale',row[2]) then Buzz.log('selected/'..row[2])
            else Buzz.log('save-failed') end
        end
        return selected
    end
    DoFlagSelectScreen=installed
end)
