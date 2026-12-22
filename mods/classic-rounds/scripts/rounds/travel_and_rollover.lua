local function settle(scores)
  BuzzerSounds.SetToNoButtons()
  for i,p in pairs(scores) do
    SetContestantIterationScore(i,p)
    UI_AvatarInterface.DoBuzzingFlipOn(i,math.abs(p),p<0 and '-' or '+')
    scoreLight(i,p)
  end
  holdCard(1.5,mode=='Globetrotter')
  for i in pairs(scores) do closePanel(i) end
  WaitSeconds(.35)
  UI_AvatarInterface.SynchronizeAllScores()
  UI_AvatarInterface.UpdateRankings()
end
local function choiceTurn()
  loadDeck()
  if #deck==0 then return end
  local world=mode=='Globetrotter'
  local id=pilot
  if not world then id=nextSeat() end
  if id and HasContestantLeftGame(id) then id=nil end
  if not world and not id then return end
  local places,indices={},{}
  for j,q in ipairs(deck) do
    local name=q[1]~='' and q[1] or titleText
    if not indices[name] and (not world or name~=location) then
      table.insert(places,name)
      indices[name]=j
      if #places==4 then break end
    end
  end
  if #places==0 then places[1]=location;indices[location]=1 end
  if not world then
    -- Keep the stake separate from the question text and refresh it
    -- after the category menu closes, even when the player timed out.
    UI_AvatarInterface.DoBuzzingFlipOn(id,pot+200,'+')
    markStake(id)
  end
  -- The shuffled deck supplies the opening stop and the next one after
  -- an all-wrong card. Only the fastest correct player earns a choice.
  local header=id and GetContestantName(id)..'   '..titleText
  if not world then
    local prompt={
      cs='Vyber kategorii',da='Vælg en kategori',de='Wähle eine Kategorie',
      el='Διάλεξε κατηγορία',es='Elige una categoría',fi='Valitse aihe',
      fr='Choisis une catégorie',hr='Odaberi kategoriju',hu='Válassz kategóriát',
      it='Scegli una categoria',ja='カテゴリーを選んでください',ko='카테고리를 선택하세요',
      nl='Kies een categorie',no='Velg en kategori',pl='Wybierz kategorię',
      pt='Escolhe uma categoria',['pt-BR']='Escolha uma categoria',
      ru='Выбери категорию',sv='Välj en kategori',tr='Kategori seç',
      uk='Вибери категорію',zh='请选择类别'
    }
    local instruction=prompt[locale] or prompt[string.sub(locale or '',1,2)] or 'Choose a category'
    header=GetContestantName(id)..' — '..instruction..'     '..titleText..': '..(pot+200)
  end
  local k=id and #places>1 and choose(id,places,header) or 1
  local place=places[k]
  local q=table.remove(deck,indices[place])
  if world then travel(place,automaticPrompt) else panelText(id,pot+200) end
  local ids=world and roster() or {id}
  header=world and place or nil
  local fastest,answers,key,tied=playCard(q,ids,header,15)
  if world then globe(-1,nil,place) end
  local scores={}
  if world then
    local hits=0
    for _,i in ipairs(ids) do
      scores[i]=answers[i]==key and 200 or 0
      if scores[i]>0 then hits=hits+1 end
    end
    -- Equal first-frame answers score normally. Neither player gets
    -- priority simply because their controller was polled first.
    react(hits==0 and 'miss' or hits==#ids and 'perfect' or 'good')
    pilot,automaticPrompt=fastest,nil
    if tied then pilot,automaticPrompt=nil,'388400'
    elseif not fastest then automaticPrompt=next(answers) and '388900' or '388800' end
  else
    closePanel(id)
    pot=pot+200
    scores[id]=fastest and pot or 0
    if fastest then react('pot');pot=0
    elseif not IsLastRoundIteration() then react('grow') else react('close') end
  end
  settle(scores)
  if world then
    if IsLastRoundIteration() then globe(0) else globe(-1,nil,place) end
  end
end
