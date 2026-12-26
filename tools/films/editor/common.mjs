export const to=(x,y,o={})=>['hand',{to:[x,y],...o}], w=s=>['wait',s], click=(x,y,s=.8)=>to(x,y,{click:1,seconds:s});
export const eye=(p,t,seconds)=>['camera',{position:p,target:t,seconds}];
// between these the film is cut
export const hidden=(...steps)=>[['cut'],...steps,['cut','on']];
// a line of text over what the field had
export const type=(x,y,text)=>[click(x,y,.6),['hand',{key:'a',ctrl:true}],['hand',{text}]];
// names that are free on every take
export const take=Date.now().toString(36).slice(-4).replace(/[0-9]/g,d=>'abcdefghij'[d]);
