
def hex4: [(. / 4096 | floor) % 16, (. / 256 | floor) % 16, (. / 16 | floor) % 16, . % 16]
  | map("0123456789abcdef"[.:.+1]) | join("");
def asc: explode | map(
    if . < 128 then [.] | implode
    elif . < 65536 then "\\u" + hex4
    else (. - 65536) as $v
      | "\\u" + ((55296 + ($v / 1024 | floor)) | hex4)
      + "\\u" + ((56320 + ($v % 1024)) | hex4)
    end) | join("");
def py0: if type == "object" then
    "{" + ([to_entries[] | (.key | tojson) + ": " + (.value | py0)] | join(", ")) + "}"
  elif type == "array" then "[" + (map(py0) | join(", ")) + "]"
  else tojson end;
def py: py0 | asc;

    def errbody($c):
      if $c == "cannotCalculateChanges" then {code: "cannotCalculateChanges", description: "server cannot calculate changes"}
      else {code: "stateMismatch", description: "state has changed"} end;
    def acct_of($a): if ($a | type) == "object" and ($a | has("accountId")) then $a.accountId else "" end;
    def pystr: if type == "string" then . elif . == null then "None"
      elif . == true then "True" elif . == false then "False" else tojson end;
    def note($state; $name):
      $state | .trace = (((.trace // []) + [$name])[-120:]);
    def changes_since($revs; $since):
      ($revs | to_entries | map(select(.value.state == $since)) | .[0].key) as $idx
      | if $idx == null then null
        else reduce ($revs | to_entries[] | select(.key > $idx)) as $e
          ({created:[], updated:[], destroyed:[]};
           .created += $e.value.created
           | .updated += $e.value.updated
           | .destroyed += $e.value.destroyed)
        end;
    def pick($items; $ids):
      if $ids == null then {list:$items, notFound:[]}
      elif ($ids | type) != "array" then {list:$items, notFound:[]}
      else
        {list:[ $items[] | select(.id as $id | $ids | index($id)) ],
         notFound:[ $ids[] | select(. as $id | [$items[].id] | index($id) | not) ]}
      end;
    def apply_ab_set($acct; $a):
      ($a.create // {}) as $crt
      | ($a.update // {}) as $upd
      | ($a.destroy // []) as $des
      | reduce ($crt | keys_unsorted[]) as $cid
          ({acct:$acct, created:{}, notCreated:{}};
           ($crt[$cid] + {id: ("ab-" + $cid), isDefault:false, isSubscribed:true, shareWith:{},
                          myRights:{mayRead:true, mayWrite:true, mayDelete:true, mayShare:true}}) as $obj
           | .acct.books += [$obj]
           | .created[$cid] = {id: $obj.id})
      | . as $mid
      | reduce ($upd | keys_unsorted[]) as $id
          ({acct:$mid.acct, created:$mid.created, updated:[], notFound:[], notUpdated:{}};
           if (.acct.books | map(.id) | index($id)) == null then .notFound += [$id]
           else .acct.books |= map(if .id == $id then . + ($upd[$id] | del(.id)) else . end)
                | .updated += [$id]
           end)
      | . as $u
      | reduce $des[] as $id ($u;
          if (.acct.books | map(.id) | index($id)) == null then .notFound += [$id]
          else .acct.books |= map(select(.id != $id)) | .destroyed = ((.destroyed // []) + [$id])
          end)
      | if ((.created | length) > 0) or ((.updated | length) > 0) or ((.destroyed // []) | length) > 0 then
          .acct.abSeq += 1
          | .acct.abState = ("ab-" + (.acct.abSeq | tostring))
          | .acct.abRevs += [{state:.acct.abState,
                              created:[$crt | keys_unsorted[] | "ab-" + .],
                              updated:.updated, destroyed:(.destroyed // [])}]
        else . end;
    def apply_card_set($acct; $a):
      ($a.create // {}) as $crt
      | ($a.update // {}) as $upd
      | ($a.destroy // []) as $des
      | reduce ($crt | keys_unsorted[]) as $cid
          ({acct:$acct, created:{}, notCreated:{}};
           ($crt[$cid] + {id: ("c-" + $cid)}) as $obj
           | .acct.cards += [$obj]
           | .created[$cid] = {id: $obj.id})
      | . as $mid
      | reduce ($upd | keys_unsorted[]) as $id
          ({acct:$mid.acct, created:$mid.created, updated:[], notFound:[], notUpdated:{}};
           if (.acct.cards | map(.id) | index($id)) == null then .notFound += [$id]
           else .acct.cards |= map(if .id == $id then . + ($upd[$id] | del(.id)) else . end)
                | .updated += [$id]
           end)
      | . as $u
      | reduce $des[] as $id ($u;
          if (.acct.cards | map(.id) | index($id)) == null then .notFound += [$id]
          else .acct.cards |= map(select(.id != $id)) | .destroyed = ((.destroyed // []) + [$id])
          end)
      | if ((.created | length) > 0) or ((.updated | length) > 0) or ((.destroyed // []) | length) > 0 then
          .acct.cardSeq += 1
          | .acct.cardState = ("card-" + (.acct.cardSeq | tostring))
          | .acct.cardRevs += [{state:.acct.cardState,
                                created:[$crt | keys_unsorted[] | "c-" + .],
                                updated:.updated, destroyed:(.destroyed // [])}]
        else . end;
    def apply_mbx_set($acct; $a):
      ($a.update // {}) as $upd
      | ($a.destroy // []) as $des
      | reduce ($upd | keys_unsorted[]) as $id
          ({acct:$acct, updated:[], notFound:[]};
           if (.acct.mailboxes | map(.id) | index($id)) == null then .notFound += [$id]
           else .acct.mailboxes |= map(if .id == $id then . + ($upd[$id] | del(.id)) else . end)
                | .updated += [$id]
           end)
      | . as $mid
      | reduce $des[] as $id ($mid;
          if (.acct.mailboxes | map(.id) | index($id)) == null then .notFound += [$id]
          else .acct.mailboxes |= map(select(.id != $id)) | .destroyed = ((.destroyed // []) + [$id])
          end)
      | if ((.updated | length) > 0) or ((.destroyed // []) | length) > 0 then
          .acct.mbxSeq += 1
          | .acct.mbxState = ("mbx-" + (.acct.mbxSeq | tostring))
          | .acct.mbxRevs += [{state:.acct.mbxState, created:[], updated:.updated, destroyed:(.destroyed // [])}]
        else . end;
    def email_state_of($acct):
      if ($acct | type) == "object" and (($acct.emailState | type) == "string") then $acct.emailState else "em-1" end;
    def apply_email_patch($obj; $patch):
      if ($obj | type) != "object" or ($patch | type) != "object" then $obj
      else reduce ($patch | keys_unsorted[]) as $k ($obj;
        if $k == "mailboxIds" then .mailboxIds = $patch.mailboxIds
        elif $k == "keywords" then .keywords = $patch.keywords
        elif ($k | startswith("keywords/")) then
          ($k[9:]) as $kw
          | if $patch[$k] == null then .keywords = ((.keywords // {}) | del(.[$kw]))
            else .keywords = ((.keywords // {}) + {($kw): $patch[$k]}) end
        else .[$k] = $patch[$k] end)
      end;
    def stored_email($acct; $obj):
      if ($obj | type) != "object" then $obj
      else (($acct.emails // {})[$obj.id] // null) as $p
        | if $p == null then $obj
          elif $p.destroyed == true then null
          elif ($p.id | type) == "string" then $p
          else apply_email_patch($obj; ($p | del(.destroyed))) end
      end;
    def eindex($id):
      if ($id | type) != "string" or ($id | test("^e[0-9]+$") | not) then null
      else ($id[1:] | tonumber) end;
    def created_of($acct):
      [($acct.emails // {}) | to_entries[]
        | select((.value | type) == "object")
        | select(.value.destroyed != true)
        | select((.value.id | type) == "string")
        | .value];
    def email_live($acct; $id; $n):
      (eindex($id)) as $i
      | if $i != null and $n > 0 and $i >= 0 and $i < $n
           and (((($acct.emails // {})[$id] // {}).destroyed) != true) then true
        elif (((($acct.emails // {})[$id] // {}) | type) == "object")
           and ((($acct.emails // {})[$id].destroyed) != true)
           and ((($acct.emails // {})[$id].id) == $id) then true
        else false end;
    def apply_email_set($acct; $a; $n):
      ($a.create // {}) as $crt
      | ($a.update // {}) as $upd
      | ($a.destroy // []) as $des
      | reduce ($crt | keys_unsorted[]) as $cid
          ({acct:$acct, created:{}, createdIds:[], updated:[], destroyed:[], notCreated:{}, notUpdated:{}};
           ($crt[$cid]) as $src
           | if ($src | type) != "object" then
               .notCreated[$cid] = {type:"invalidProperties", description:"create must be an object"}
             else
               .acct.emailCreateSeq = ((.acct.emailCreateSeq // 0) + 1)
               | ("c" + (.acct.emailCreateSeq | tostring)) as $nid
               | (($src.bodyValues // {}).body.value // $src.preview // "") as $text
               | .acct.emails[$nid] = ($src + {
                   id:$nid,
                   threadId:("t" + $nid),
                   blobId:("b" + $nid),
                   receivedAt:((now | floor) | todate),
                   sentAt:((now | floor) | todate),
                   preview:$text,
                   size:($text | length),
                   hasAttachment:false
                 })
               | .created[$cid] = {id:$nid, threadId:("t" + $nid), blobId:("b" + $nid), size:($text | length)}
               | .createdIds += [$nid]
             end)
      | . as $made
      | reduce ($upd | keys_unsorted[]) as $id ($made;
           if (email_live(.acct; $id; $n) | not) then
               .notUpdated[$id] = {type:"notFound", description:"missing"}
             else
               (eindex($id)) as $i
               | if $i != null then
                   .acct.emails[$id] = apply_email_patch((.acct.emails[$id] // {}); $upd[$id])
                 else
                   .acct.emails[$id] = apply_email_patch(.acct.emails[$id]; $upd[$id])
                 end
               | .updated += [$id]
             end)
      | . as $mid
      | reduce $des[] as $id ($mid;
          if (email_live(.acct; $id; $n) | not) then
              .notDestroyed = ((.notDestroyed // {}) + {($id): {type:"notFound", description:"missing"}})
            else
              .acct.emails[$id] = {destroyed:true}
              | .destroyed = ((.destroyed // []) + [$id])
            end)
      | if ((.createdIds | length) > 0) or ((.updated | length) > 0) or ((.destroyed // []) | length) > 0 then
          .acct.emailSeq = ((.acct.emailSeq // 1) + 1)
          | .acct.emailState = ("em-" + (.acct.emailSeq | tostring))
          | .acct.emailRevs = ((.acct.emailRevs // []) +
              [{state:.acct.emailState, created:(.createdIds // []), updated:.updated, destroyed:(.destroyed // [])}])
        else . end;
    def canned($m; $a):
      if $m == "Email/get" then
        [$m, {accountId: acct_of($a), list: [], notFound: [], state: "state-1"}]
      elif $m == "Email/query" then
        [$m, {accountId: acct_of($a), queryState: "qs-1", ids: [], total: 0, canCalculateChanges: true}]
      elif $m == "Email/changes" then
        [$m, {accountId: acct_of($a), oldState: ($a.sinceState // "em-1"), newState: "em-1",
              hasMoreChanges: false, created: [], updated: [], destroyed: []}]
      elif $m == "Thread/changes" then
        [$m, {accountId: acct_of($a), oldState: ($a.sinceState // "th-1"), newState: "th-1",
              hasMoreChanges: false, created: [], updated: [], destroyed: []}]
      elif $m == "Account/set" or $m == "Account/subscribe" then
        [$m, {accountId: acct_of($a), created: {}, updated: {}, destroyed: {}, notFound: {}, state: "state-1"}]
      elif $m == "Capability/get" then [$m, {}]
      else ["error", {code: "unknownMethod", description: ("unknown method " + ($m | pystr))}]
      end;
    def eobj($i):
      {
        id: ("e" + ($i | tostring)),
        threadId: ("t" + ($i | tostring)),
        mailboxIds: {in: true},
        keywords: (if ($i % 5) == 0 then {"$seen": true, "$flagged": true} else {"$seen": true} end),
        size: (1000 + $i),
        receivedAt: ((1700000000 + $i) | todate),
        sentAt: ((1700000000 + $i - 30) | todate),
        messageId: [("<e" + ($i | tostring) + "@test-a.local>")],
        inReplyTo: null,
        references: null,
        subject: ("Hello " + ($i | tostring)),
        from: [{name: "Ann", email: "ann@example.com"}],
        to: [{name: "Andrew", email: "andrew@test-a.local"}],
        cc: [{name: "Bea", email: "bea@example.com"}],
        bcc: [],
        replyTo: [{name: "Ann", email: "ann@example.com"}],
        preview: ("preview " + ($i | tostring)),
        hasAttachment: (if ($i % 7) == 0 then true else false end),
        blobId: ("b" + ($i | tostring))
      };
    def wants_body($a):
      ($a.fetchTextBodyValues // false) == true
      or ($a.fetchHTMLBodyValues // false) == true
      or ((($a.properties // []) | index("bodyValues")) != null);
    def with_body($a; $obj):
      if wants_body($a) then
        if $mailkind == "cid" and $obj.id == "e0" then
          $obj + {
            textBody: [{partId:"1", type:"text/plain"}],
            htmlBody: [{partId:"2", type:"text/html"}],
            bodyValues: {
              "1": {value: "Sign off", isEncodingProblem:false, isTruncated:false},
              "2": {value: "<p>Sign off <img src=\"cid:logo@pavillion.test\"></p>", isEncodingProblem:false, isTruncated:false}
            },
            bodyStructure: {
              partId:"0", type:"multipart/related",
              subParts: [
                {partId:"a", type:"multipart/alternative", subParts: [
                  {partId:"1", type:"text/plain"},
                  {partId:"2", type:"text/html"}
                ]},
                {partId:"3", type:"image/png", cid:"logo@pavillion.test", name:"logo.png", size:68, disposition:"inline"}
              ]
            },
            attachments: [{partId:"3", type:"image/png", cid:"logo@pavillion.test", name:"logo.png", size:68, disposition:"inline"}],
            "header:List-Id:asText": "list.example",
            "header:Authentication-Results:asText": "example.com; dkim=pass"
          }
        elif $mailkind == "remote" and $obj.id == "e0" then
          $obj + {
            textBody: [{partId:"1", type:"text/plain"}],
            htmlBody: [{partId:"2", type:"text/html"}],
            bodyValues: {
              "1": {value: "Hello e0", isEncodingProblem:false, isTruncated:false},
              "2": {value: ("<p>Hello e0</p><img src=\"https://" + $mailhost + "/img/pixel.png\">"), isEncodingProblem:false, isTruncated:false}
            },
            bodyStructure: {
              partId:"0", type:"multipart/alternative",
              subParts: [{partId:"1", type:"text/plain"}, {partId:"2", type:"text/html"}]
            },
            attachments: [],
            "header:List-Id:asText": "list.example",
            "header:Authentication-Results:asText": "example.com; dkim=pass"
          }
        elif $mailkind == "redirect" and $obj.id == "e0" then
          $obj + {
            textBody: [{partId:"1", type:"text/plain"}],
            htmlBody: [{partId:"2", type:"text/html"}],
            bodyValues: {
              "1": {value: "Hello e0", isEncodingProblem:false, isTruncated:false},
              "2": {value: ("<p>Hello e0</p><img src=\"http://127.0.0.1:" + $mailhttp + "/img/moved.png\">"), isEncodingProblem:false, isTruncated:false}
            },
            bodyStructure: {
              partId:"0", type:"multipart/alternative",
              subParts: [{partId:"1", type:"text/plain"}, {partId:"2", type:"text/html"}]
            },
            attachments: [],
            "header:List-Id:asText": "list.example",
            "header:Authentication-Results:asText": "example.com; dkim=pass"
          }
        elif $mailkind == "hop" and $obj.id == "e0" then
          $obj + {
            textBody: [{partId:"1", type:"text/plain"}],
            htmlBody: [{partId:"2", type:"text/html"}],
            bodyValues: {
              "1": {value: "Hello e0", isEncodingProblem:false, isTruncated:false},
              "2": {value: ("<p>Hello e0</p><img src=\"https://" + $mailhost + "/img/hop.png\">"), isEncodingProblem:false, isTruncated:false}
            },
            bodyStructure: {
              partId:"0", type:"multipart/alternative",
              subParts: [{partId:"1", type:"text/plain"}, {partId:"2", type:"text/html"}]
            },
            attachments: [],
            "header:List-Id:asText": "list.example",
            "header:Authentication-Results:asText": "example.com; dkim=pass"
          }
        else
          $obj + {
            textBody: [{partId:"1", type:"text/plain"}],
            htmlBody: [{partId:"2", type:"text/html"}],
            bodyValues: {
              "1": {value: ("Hello " + $obj.id), isEncodingProblem:false, isTruncated:false},
              "2": {value: ("<p>Hello " + $obj.id + "</p>"), isEncodingProblem:false, isTruncated:false}
            },
            bodyStructure: {
              partId:"0", type:"multipart/alternative",
              subParts: [{partId:"1", type:"text/plain"}, {partId:"2", type:"text/html"}]
            },
            attachments: [],
            "header:List-Id:asText": "list.example",
            "header:Authentication-Results:asText": "example.com; dkim=pass"
          }
        end
      else $obj end;
    def qids($n; $pos; $lim; $desc):
      if $n <= 0 or $lim <= 0 then []
      else
        [range(0; $lim) |
          (if $desc then ($n - 1 - $pos - .) else ($pos + .) end) as $i |
          select($i >= 0 and $i < $n) | ("e" + ($i | tostring))]
      end;
    def D: if ($delta | length) > 0 and ($delta[0] | type) == "object" then $delta[0] else {} end;
    def as_arr($v): if ($v | type) == "array" then $v else [] end;
    def as_obj($v): if ($v | type) == "object" then $v else {} end;
    def d_mail($aid):
      $aid == "a1" and (
        (D | has("emailState")) or (D | has("cannotEmail")) or (D | has("update"))
        or (D | has("create")) or (D | has("destroy")) or (D | has("threadState"))
        or (D | has("cannotThread")) or (D | has("threadUpdate")) or (D | has("threadDestroy"))
      );
    def d_box($aid):
      $aid == "a1" and (
        (D | has("mailboxState")) or (D | has("mailbox")) or (D | has("mailboxChanges"))
      );
    def merge_email($base; $upd):
      if ($upd | type) != "object" then $base
      else ($base + $upd)
        | (if ($upd | has("keywords")) then .keywords = $upd.keywords else . end)
        | (if ($upd | has("mailboxIds")) then .mailboxIds = $upd.mailboxIds else . end)
      end;
    def addr_text($list):
      if ($list | type) != "array" then ""
      else [$list[] | (((.name // "") + " " + (.email // "")))] | join(" ") end;
    def has_kw($e; $k):
      ((($e.keywords // {})[$k] // false) == true);
    def contains_ci($hay; $need):
      (($hay // "") | ascii_downcase | contains(($need // "") | ascii_downcase));
    def match_cond($e; $f):
      if $f == null or $f == {} then true
      elif ($f | type) != "object" then true
      elif $f.operator == "AND" then ([$f.conditions[]? | match_cond($e; .)] | all)
      elif $f.operator == "OR" then ([$f.conditions[]? | match_cond($e; .)] | any)
      elif $f.operator == "NOT" then (([$f.conditions[]? | match_cond($e; .)] | any) | not)
      elif ($f.inMailbox | type) == "string" then ((($e.mailboxIds // {})[$f.inMailbox] // false) == true)
      elif ($f.text | type) == "string" then
        contains_ci((($e.subject // "") + " " + ($e.preview // "") + " " + addr_text($e.from) + " " + addr_text($e.to)); $f.text)
      elif ($f.subject | type) == "string" then contains_ci($e.subject; $f.subject)
      elif ($f.from | type) == "string" then contains_ci(addr_text($e.from); $f.from)
      elif ($f.to | type) == "string" then contains_ci(addr_text($e.to); $f.to)
      elif ($f.cc | type) == "string" then contains_ci(addr_text($e.cc); $f.cc)
      elif $f.hasAttachment == true then ($e.hasAttachment == true)
      elif $f.hasAttachment == false then ($e.hasAttachment != true)
      elif ($f.hasKeyword | type) == "string" then has_kw($e; $f.hasKeyword)
      elif ($f.notKeyword | type) == "string" then (has_kw($e; $f.notKeyword) | not)
      elif ($f.before | type) == "string" then (($e.receivedAt // "") < $f.before)
      elif ($f.after | type) == "string" then (($e.receivedAt // "") >= $f.after)
      else true end;
    def live_emails($acct; $n):
      ([range(0; $n) | eobj(.)
         | select(.id as $id | (as_arr(D.destroy) | index($id)) | not)
         | merge_email(.; as_obj(D.update)[.id])]
       + [as_arr(D.create)[] | select((.id | type) == "string")
            | select(.id as $id | (as_arr(D.destroy) | index($id)) | not)]
       + created_of($acct));
    def email_change_rows:
      ([as_arr(D.destroy)[] | select(type == "string") | {kind:"destroy", id:.}]
       + [as_obj(D.update) | keys_unsorted[] | {kind:"update", id:.}]
       + [as_arr(D.create)[] | select((.id | type) == "string") | {kind:"create", id:.id}]);
    def thread_change_rows:
      ([as_arr(D.threadDestroy)[] | select(type == "string") | {kind:"destroy", id:.}]
       + [as_arr(D.threadUpdate)[] | select((.id | type) == "string") | {kind:"update", id:.id}]);
    def slice_changes($rows; $since; $anchor; $prefix; $final; $max; $cannot):
      if $cannot == true or ($final | type) != "string" or $final == "" then "cannot"
      elif $since == $final then {created:[], updated:[], destroyed:[], more:false, new:$final}
      else
        (if $since == $anchor then 0
         elif ($since | type) == "string" and ($since | startswith($prefix)) then
           ($since | ltrimstr($prefix)) as $rest
           | if ($rest | test("^[0-9]+$")) then ($rest | tonumber) else -1 end
         else -1 end) as $start
        | if $start < 0 or $start > ($rows | length) then "cannot"
          else
            (if ($max | type) != "number" or $max < 1 then 1 else $max end) as $lim
            | $rows[$start:$start+$lim] as $slice
            | ($start + ($slice | length)) as $next
            | ($next < ($rows | length)) as $more
            | {created:[$slice[] | select(.kind == "create") | .id],
               updated:[$slice[] | select(.kind == "update") | .id],
               destroyed:[$slice[] | select(.kind == "destroy") | .id],
               more:$more,
               new:(if $more then ($prefix + ($next | tostring)) else $final end)}
          end
      end;
    def changes_out($state; $m; $aid; $since; $got):
      if $got == "cannot" then
        [note($state; ($m + ":cannot")),
         ["error", {type:"cannotCalculateChanges", description:"server cannot calculate changes"}]]
      else
        [note($state; ($m + ":" + (($got.created | length) | tostring) + ":"
              + (($got.updated | length) | tostring) + ":" + (($got.destroyed | length) | tostring)
              + ":" + (if $got.more then "more" else "done" end))),
         [$m, {accountId:$aid, oldState:($since // ""), newState:$got.new, hasMoreChanges:$got.more,
               created:$got.created, updated:$got.updated, destroyed:$got.destroyed}]]
      end;
    def one($state; $m; $a):
      acct_of($a) as $aid
      | ($state[$domain][$aid] // null) as $acct
      | if $m == "Mailbox/get" or $m == "Identity/get" or $m == "Mailbox/changes" or $m == "Identity/changes" or $m == "Mailbox/set" or $m == "Mailbox/query" then
          if $acct == null then
            if $m == "Mailbox/set" then
              [$state, ["error", {code: "accountNotFound", description: "unknown account"}]]
            elif $m == "Mailbox/query" then
              [$state, [$m, {accountId:$aid, queryState:"mbx-1", canCalculateChanges:false,
                             position:0, ids:[], total:0}]]
            elif $m == "Mailbox/changes" or $m == "Identity/changes" then
              [$state, [$m, {accountId:$aid, oldState:($a.sinceState // ""), newState:"mbx-1",
                             hasMoreChanges:false, created:[], updated:[], destroyed:[]}]]
            else
              [$state, [$m, {accountId:$aid, state:"mbx-1", list:[], notFound:[]}]]
            end
          elif $m == "Mailbox/query" then
            (($a.position // 0) | if . < 0 then 0 else . end) as $pos
            | (($a.limit // 500) | if . < 1 then 1 else . end) as $lim
            | ($acct.mailboxes | map(.id)) as $ids
            | ($ids | length) as $total
            | [note($state; "Mailbox/query"),
               [$m, {accountId:$aid, queryState:$acct.mbxState, canCalculateChanges:false,
                     position:$pos, ids:$ids[$pos:$pos+$lim],
                     total:(if $a.calculateTotal == true then $total else null end)}]]
          elif $m == "Mailbox/get" then
            (if ($a | has("ids")) and ($a.ids != null) then $acct.mailboxes else $acct.mailboxes[0:$mbxcap] end) as $boxes
            | (pick($boxes; (if $a | has("ids") then $a.ids else null end))) as $p
            | (if d_box($aid) then [$p.list[] | . + (as_obj(D.mailbox)[.id] // {})] else $p.list end) as $listed
            | [note($state; "Mailbox/get"),
               [$m, {accountId:$aid, state:$acct.mbxState, list:$listed, notFound:$p.notFound}]]
          elif $m == "Identity/get" then
            (pick($acct.identities; (if $a | has("ids") then $a.ids else null end))) as $p
            | [note($state; "Identity/get"),
               [$m, {accountId:$aid, state:$acct.idnState, list:$p.list, notFound:$p.notFound}]]
          elif $m == "Mailbox/changes" then
            if d_box($aid) and ((D.mailboxState | type) == "string") and ($a.sinceState // "") == D.mailboxState then
              [note($state; "Mailbox/changes"),
               [$m, {accountId:$aid, oldState:D.mailboxState, newState:D.mailboxState,
                     hasMoreChanges:false, created:[], updated:[], destroyed:[]}]]
            elif d_box($aid) and ((D.mailboxState | type) == "string")
                 and ($a.sinceState // "") == $acct.mbxState
                 and ((as_arr(D.mailboxChanges) | length) > 0) then
              [note($state; "Mailbox/changes"),
               [$m, {accountId:$aid, oldState:$acct.mbxState, newState:D.mailboxState,
                     hasMoreChanges:false, created:[], updated:as_arr(D.mailboxChanges), destroyed:[]}]]
            else
              changes_since($acct.mbxRevs; ($a.sinceState // "")) as $ch
              | if $ch == null then
                  [note($state; "Mailbox/changes"),
                   ["error", {type: "cannotCalculateChanges", description: "server cannot calculate changes"}]]
                else
                  [note($state; "Mailbox/changes"),
                   [$m, {accountId:$aid, oldState:($a.sinceState // ""), newState:$acct.mbxState,
                         hasMoreChanges:false, created:$ch.created, updated:$ch.updated, destroyed:$ch.destroyed}]]
                end
            end
          elif $m == "Identity/changes" then
            if ($a.sinceState // "") == $acct.idnState then
              [note($state; "Identity/changes"),
               [$m, {accountId:$aid, oldState:$acct.idnState, newState:$acct.idnState,
                     hasMoreChanges:false, created:[], updated:[], destroyed:[]}]]
            else
              [note($state; "Identity/changes"),
               ["error", {type: "cannotCalculateChanges", description: "server cannot calculate changes"}]]
            end
          else
            apply_mbx_set($acct; $a) as $done
            | ($state | .[$domain][$aid] = $done.acct) as $next
            | [note($next; "Mailbox/set"),
               [$m, {accountId:$aid, oldState:$acct.mbxState, newState:$done.acct.mbxState,
                     created:{}, updated:(reduce $done.updated[] as $id ({}; .[$id] = null)),
                     destroyed:($done.destroyed // []), notFound:$done.notFound}]]
          end
        elif $m == "Email/set" then
          (if $aid == "a1" and $emailn > 0 then $emailn else 0 end) as $n
          | if $acct == null then
              [$state, ["error", {type:"accountNotFound", description:"unknown account"}]]
            else
              (if d_mail($aid) then (D.emailState // email_state_of($acct)) else email_state_of($acct) end) as $cur
              | if (($a.ifInState | type) == "string") and $a.ifInState != "" and $a.ifInState != $cur then
                  [note($state; "Email/set:stateMismatch"),
                   ["error", {type:"stateMismatch", description:"state has changed"}]]
                else
                  apply_email_set($acct; $a; $n) as $done
                  | ($state | .[$domain][$aid] = $done.acct) as $next
                  | [note($next; "Email/set"),
                     [$m, {accountId:$aid, oldState:$cur, newState:(if d_mail($aid) then (D.emailState // $done.acct.emailState) else $done.acct.emailState end),
                           created:($done.created // {}), updated:(reduce $done.updated[] as $id ({}; .[$id] = null)),
                           destroyed:($done.destroyed // []),
                           notCreated:($done.notCreated // {}),
                           notUpdated:($done.notUpdated // {}),
                           notDestroyed:($done.notDestroyed // {})}]]
                end
            end
        elif $m == "Email/query" or $m == "Email/get" or $m == "Thread/get"
             or $m == "Email/changes" or $m == "Thread/changes" then
          (if $aid == "a1" and $emailn > 0 then $emailn else 0 end) as $n
          | if d_mail($aid) and ($m == "Email/changes" or $m == "Thread/changes") then
              (($a.maxChanges // 500) | if type != "number" then 500 else . end) as $max
              | (if $m == "Email/changes" then
                   slice_changes(email_change_rows; ($a.sinceState // ""); "em-1"; "em-part-";
                                 (D.emailState // ""); $max; (D.cannotEmail == true))
                 else
                   slice_changes(thread_change_rows; ($a.sinceState // ""); "th-1"; "th-part-";
                                 (D.threadState // ""); $max; (D.cannotThread == true))
                 end) as $got
              | changes_out($state; $m; $aid; ($a.sinceState // ""); $got)
            elif d_mail($aid) and $m == "Email/query" then
              (($a.position // 0) | if . < 0 then 0 else . end) as $pos
              | (($a.limit // 500) | if . < 1 then 1 else . end) as $ask
              | (if $ask > $mbxcap then $mbxcap else $ask end) as $lim
              | ((($a.sort // []) | if type == "array" and length > 0 then .[0] else {} end)) as $sort
              | ($sort.property == "receivedAt" and $sort.isAscending == false) as $desc
              | ($a.filter) as $filter
              | (live_emails($acct; $n)
                 | map(select(match_cond(.; $filter)))
                 | sort_by(.receivedAt) | if $desc then reverse else . end) as $ordered
              | ($ordered | length) as $total
              | ($ordered[$pos:$pos+$lim] | map(.id)) as $ids
              | [note($state; ("Email/query:" + ($pos | tostring) + ":" + ($ask | tostring))),
                 [$m, {accountId:$aid, queryState:(D.emailState // "em-1"), canCalculateChanges:false,
                       position:$pos, ids:$ids, total:$total}]]
            elif d_mail($aid) and $m == "Email/get" then
              (live_emails($acct; $n)) as $all
              | (if ($a.ids | type) == "array" then $a.ids else [] end) as $ids
              | (reduce $ids[] as $id ({list:[], notFound:[]};
                  (first($all[] | select(.id == $id)) // null) as $hit
                  | if $hit == null then .notFound += [$id]
                    else
                      # Header Email/get can omit blobId. A body Email/get still
                      # names it, which is the live path that posts BodyCore.
                      (if (((($a.properties // []) | index("bodyStructure")) != null)
                           and (($hit.blobId | type) != "string" or $hit.blobId == "")
                           and ($id | type) == "string" and ($id | test("^e[0-9]+$")))
                       then $hit + {blobId: ("b" + $id[1:])}
                       else $hit end) as $got
                      | .list += [with_body($a; $got)]
                    end)) as $p
              | [note($state; "Email/get"),
                 [$m, {accountId:$aid, state:(D.emailState // "em-1"), list:$p.list, notFound:$p.notFound}]]
            elif d_mail($aid) then
              (live_emails($acct; $n)) as $all
              | (if ($a.ids | type) == "array" then $a.ids else [] end) as $ids
              | (reduce $ids[] as $id ({list:[], notFound:[]};
                  if ($id | type) != "string" or ((as_arr(D.threadDestroy) | index($id)) != null) then
                    .notFound += [$id]
                  else
                    (first(as_arr(D.threadUpdate)[] | select(.id == $id)) // null) as $upd
                    | if $upd != null then .list += [$upd]
                      else
                        ([$all[] | select(.threadId == $id) | .id]) as $eids
                        | if ($eids | length) == 0 then .notFound += [$id]
                          else .list += [{id:$id, emailIds:$eids}] end
                      end
                  end)) as $p
              | [note($state; "Thread/get"),
                 [$m, {accountId:$aid, state:(D.threadState // "th-1"), list:$p.list, notFound:$p.notFound}]]
            elif $m == "Email/changes" then
              changes_since(($acct.emailRevs // [{state:"em-1", created:[], updated:[], destroyed:[]}]); ($a.sinceState // "")) as $ch
              | if $ch == null then
                  [note($state; "Email/changes"),
                   ["error", {type: "cannotCalculateChanges", description: "server cannot calculate changes"}]]
                else
                  [note($state; ("Email/changes:" + (($ch.created | length) | tostring) + ":"
                        + (($ch.updated | length) | tostring) + ":" + (($ch.destroyed | length) | tostring) + ":done")),
                   [$m, {accountId:$aid, oldState:($a.sinceState // ""), newState:email_state_of($acct),
                         hasMoreChanges:false, created:$ch.created, updated:$ch.updated, destroyed:$ch.destroyed}]]
                end
            elif $m == "Thread/changes" then
              [$state, canned($m; $a)]
            elif $m == "Email/query" then
              (($a.position // 0) | if . < 0 then 0 else . end) as $pos
              | (($a.limit // 500) | if . < 1 then 1 else . end) as $ask
              | (if $ask > $mbxcap then $mbxcap else $ask end) as $lim
              | ((($a.sort // []) | if type == "array" and length > 0 then .[0] else {} end)) as $sort
              | ($sort.property == "receivedAt" and $sort.isAscending == false) as $desc
              | (([range(0; $n) | eobj(.) | stored_email($acct; .) | select(. != null)] + created_of($acct))
                 | map(select(match_cond(.; $a.filter)))
                 | sort_by(.receivedAt) | if $desc then reverse else . end) as $ordered
              | ($ordered | length) as $total
              | ($ordered[$pos:$pos+$lim] | map(.id)) as $ids
              | [note($state; ("Email/query:" + ($pos | tostring) + ":" + ($ask | tostring))),
                 [$m, {accountId:$aid, queryState:email_state_of($acct), canCalculateChanges:false,
                       position:$pos, ids:$ids, total:$total}]]
            elif $m == "Email/get" then
              (if ($a.ids | type) == "array" then $a.ids else [] end) as $ids
              | (reduce $ids[] as $id ({list:[], notFound:[]};
                  (eindex($id)) as $i
                  | if $i != null and $n > 0 and $i >= 0 and $i < $n then
                      (stored_email($acct; eobj($i))) as $obj
                      | if $obj == null then .notFound += [$id]
                        else .list += [with_body($a; $obj)] end
                    elif (((($acct.emails // {})[$id] // {}) | type) == "object")
                         and ((($acct.emails // {})[$id].destroyed) != true)
                         and ((($acct.emails // {})[$id].id) == $id) then
                      .list += [with_body($a; $acct.emails[$id])]
                    else .notFound += [$id] end)) as $p
              | [note($state; "Email/get"),
                 [$m, {accountId:$aid, state:email_state_of($acct), list:$p.list, notFound:$p.notFound}]]
            else
              (if ($a.ids | type) == "array" then $a.ids else [] end) as $ids
              | (reduce $ids[] as $id ({list:[], notFound:[]};
                  if ($id | type) == "string" and ($id | test("^t[0-9]+$")) and $n > 0
                     and (($id[1:] | tonumber) < $n) then
                    .list += [{id:$id, emailIds:[("e" + $id[1:])]}]
                  else .notFound += [$id] end)) as $p
              | [note($state; "Thread/get"),
                 [$m, {accountId:$aid, state:"th-1", list:$p.list, notFound:$p.notFound}]]
            end
        elif $m == "AddressBook/get" or $m == "AddressBook/changes" or $m == "AddressBook/set" or $m == "ContactCard/get"
             or $m == "ContactCard/query" or $m == "ContactCard/changes" or $m == "ContactCard/set" then
          if $acct == null then
            [$state, ["error", {type:"accountNotFound", description:"unknown account"}]]
          elif $m == "AddressBook/get" then
            (pick(($acct.books // []); (if $a | has("ids") then $a.ids else null end))) as $p
            | [note($state; "AddressBook/get"),
               [$m, {accountId:$aid, state:($acct.abState // "ab-1"), list:$p.list, notFound:$p.notFound}]]
          elif $m == "AddressBook/changes" then
            changes_since(($acct.abRevs // [{state:"ab-1", created:[], updated:[], destroyed:[]}]); ($a.sinceState // "")) as $ch
            | if $ch == null then
                [note($state; "AddressBook/changes"),
                 ["error", {type: "cannotCalculateChanges", description: "server cannot calculate changes"}]]
              else
                [note($state; "AddressBook/changes"),
                 [$m, {accountId:$aid, oldState:($a.sinceState // ""), newState:($acct.abState // "ab-1"),
                       hasMoreChanges:false, created:$ch.created, updated:$ch.updated, destroyed:$ch.destroyed}]]
              end
          elif $m == "AddressBook/set" then
            apply_ab_set($acct; $a) as $done
            | ($state | .[$domain][$aid] = $done.acct) as $next
            | [note($next; "AddressBook/set"),
               [$m, {accountId:$aid, oldState:($acct.abState // "ab-1"), newState:($done.acct.abState // "ab-1"),
                     created:($done.created // {}), updated:(reduce ($done.updated // [])[] as $id ({}; .[$id] = null)),
                     destroyed:($done.destroyed // []), notCreated:($done.notCreated // {}),
                     notUpdated:($done.notUpdated // {}), notDestroyed:{}}]]
          elif $m == "ContactCard/query" then
            (($a.position // 0) | if . < 0 then 0 else . end) as $pos
            | (($a.limit // 500) | if . < 1 then 1 else . end) as $lim
            | (($acct.cards // []) | map(.id)) as $ids
            | [note($state; "ContactCard/query"),
               [$m, {accountId:$aid, queryState:($acct.cardState // "card-1"), canCalculateChanges:true,
                     position:$pos, ids:$ids[$pos:$pos+$lim],
                     total:(if $a.calculateTotal == true then ($ids | length) else null end)}]]
          elif $m == "ContactCard/get" then
            (pick(($acct.cards // []); (if $a | has("ids") then $a.ids else null end))) as $p
            | [note($state; "ContactCard/get"),
               [$m, {accountId:$aid, state:($acct.cardState // "card-1"), list:$p.list, notFound:$p.notFound}]]
          elif $m == "ContactCard/changes" then
            changes_since(($acct.cardRevs // [{state:"card-1", created:[], updated:[], destroyed:[]}]); ($a.sinceState // "")) as $ch
            | if $ch == null then
                [note($state; "ContactCard/changes"),
                 ["error", {type: "cannotCalculateChanges", description: "server cannot calculate changes"}]]
              else
                [note($state; "ContactCard/changes"),
                 [$m, {accountId:$aid, oldState:($a.sinceState // ""), newState:($acct.cardState // "card-1"),
                       hasMoreChanges:false, created:$ch.created, updated:$ch.updated, destroyed:$ch.destroyed}]]
              end
          else
            if (($a.ifInState | type) == "string") and $a.ifInState != "" and $a.ifInState != ($acct.cardState // "card-1") then
              [note($state; "ContactCard/set:stateMismatch"),
               ["error", {type:"stateMismatch", description:"state has changed"}]]
            else
              apply_card_set($acct; $a) as $done
              | ($state | .[$domain][$aid] = $done.acct) as $next
              | [note($next; "ContactCard/set"),
                 [$m, {accountId:$aid, oldState:($acct.cardState // "card-1"), newState:($done.acct.cardState // "card-1"),
                       created:($done.created // {}), updated:(reduce ($done.updated // [])[] as $id ({}; .[$id] = null)),
                       destroyed:($done.destroyed // []), notCreated:($done.notCreated // {}),
                       notUpdated:($done.notUpdated // {}), notDestroyed:{}}]]
            end
          end
        else
          [$state, canned($m; $a)]
        end;
    def canon:
      if type == "object" then
        to_entries | sort_by(.key) | map({key: .key, value: (.value | canon)}) | from_entries
      elif type == "array" then map(canon)
      else . end;
    def pointer($obj; $path):
      if $obj == null or ($path | type) != "string" then null
      else reduce ($path | split("/") | map(select(length > 0)))[] as $p
        ($obj; if . == null then null else .[$p] end)
      end;
    def deref($args; $done):
      if ($args | type) != "object" then {}
      else reduce ($args | keys_unsorted[]) as $k ({};
        if ($k | startswith("#")) and (($args[$k] | type) == "object") then
          ($done[$args[$k].resultOf] // null) as $prev
          | .[$k[1:]] = (if $prev == null or ($prev.name != $args[$k].name) then null
                        else pointer($prev.args; $args[$k].path) end)
        else .[$k] = $args[$k] end)
      end;
    def recorded_for($m; $a):
      first(($recorded[0] // [])[]
        | select((.method // "") == $m)
        | select((((.arguments // {}) | canon | tojson) == ($a | canon | tojson)))
        | .response) // null;
    if ($st | length) != 1 or ($st[0] | type) != "object" then {fail:"400"}
    elif length != 1 then {fail:"400"}
    else .[0] as $req
      | if ($req | type) != "object" then {fail:"DROP"}
        elif ($req | has("methodCalls")) and ($req.methodCalls | type) != "array" then {fail:"DROP"}
        else
          reduce ($req.methodCalls // [])[] as $call ({st:$st[0], res:[], done:{}};
            if ($call | type) != "array" or ($call | length) < 3 then
              .res += [["error", {code:"invalidRequest"}, null]]
            elif (($call[0] == "Identity/get") or ($call[0] == "Identity/changes"))
                 and ((($req.using // []) | index("urn:ietf:params:jmap:submission")) == null) then
              .res += [["error", {type: "unknownMethod"}, $call[2]]]
            elif (($call[0] | startswith("AddressBook/")) or ($call[0] | startswith("ContactCard/")))
                 and ((($req.using // []) | index("urn:ietf:params:jmap:contacts")) == null) then
              .res += [["error", {type: "unknownMethod"}, $call[2]]]
            elif ($qerr == "cannotCalculateChanges" or $qerr == "stateMismatch") then
              .res += [["error", {error: errbody($qerr)}, $call[2]]]
            elif ($call[1] | type) == "object"
                 and ($call[1].__error == "cannotCalculateChanges" or $call[1].__error == "stateMismatch") then
              .res += [["error", {error: errbody($call[1].__error)}, $call[2]]]
            else
              (if ($call[1] | type) == "object" then $call[1] else {} end) as $raw
              | (deref($raw; .done)) as $args
              | (recorded_for($call[0]; $raw)) as $hit
              | if $hit != null then
                  .res += [[$call[0], $hit, $call[2]]]
                  | .done[$call[2]] = {name: $call[0], args: $hit}
                else
                  one(.st; $call[0]; $args) as $got
                  | .st = $got[0]
                  | .res += [$got[1] + [$call[2]]]
                  | .done[$call[2]] = {name: $got[1][0], args: $got[1][1]}
                end
            end)
          | .st, {methodResponses:.res, sessionState:"state-1"}
        end
    end
