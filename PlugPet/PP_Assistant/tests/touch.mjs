import test from 'node:test'
import assert from 'node:assert/strict'
import {thresholds,defaults,sample} from '../src/touch.ts'
test('阈值修改保留事件、注释、未知字段与换行',()=>{
 const s='[touch]\r\nLeft = 15,5 ; keep\r\nother=1\r\n[event]\r\nupSD=[sa:7]\r\n'
 const t=thresholds(s)
 assert.deepEqual(t.values,defaults())
 const v=[9,4,16,6,100,1]
 const next=t.update(v)
 assert.deepEqual(thresholds(next).values,v)
 assert(next.endsWith('[event]\r\nupSD=[sa:7]\r\n'))
 assert(next.includes('; keep\r\nother=1'))
 assert.deepEqual(thresholds(thresholds('[system]').update(v)).values,v)
 for(const pair of [[5,5],[100,0],[101,10],[2.5,1]])assert.throws(()=>t.update([...pair,15,5,15,5]))
 assert.throws(()=>thresholds('[touch]\nleft=10,5\nleft=11,5'))
})
test('解析三路实时电容与设备阈值',()=>{
 const data=sample('bk:touch,15,5,1,4,110,109,100,0,5,120,121,100,1,6,0,0,0,0,10,4,15,5,20,8')
 assert.equal(data[0].change,9)
 assert.equal(data[2].change,null)
 assert.equal(data[0].delta,'9.0%')
 assert.equal(data[1].pressed,1)
 assert.equal(data[2].release,8)
 assert.equal(data[2].delta,'待校准')
 assert.equal(sample('bk:touch,15,5,1'),undefined)
})

test('兼容旧固件的全局阈值并拒绝截断的扩展包',()=>{
 const line='bk:touch,15,5,1,4,110,109,100,0,5,120,121,100,1,6,0,0,0,0'
 const data=sample(line)
 assert.equal(data[0].perChannel,false)
 assert.equal(data[2].press,15)
 assert.equal(data[1].release,5)
 assert.equal(sample(line+',10,5'),undefined)
})

test('触摸引脚整组校验，旧配置不改引脚，保留注释和其他区段',()=>{
 const old=thresholds('[system]\r\nbg=112233\r\n[event]\r\nupSD=[sa:7]\r\n')
 assert.deepEqual(old.gpios,[4,5,6])
 assert(!old.update(defaults()).includes('gpios'))
 const mapped=old.update(defaults(),[1,2,7])
 assert(mapped.includes('gpios=1,2,7\r\n'))
 const t=thresholds(mapped.replace('gpios=1,2,7','GPIOS = 1, 2, 7 ; pads'))
 assert.deepEqual(t.gpios,[1,2,7])
 assert(t.update(defaults(),[13,5,4]).includes('GPIOS =13,5,4 ; pads\r\n'))
 assert.deepEqual(thresholds(t.update(defaults())).gpios,[1,2,7])
 for (const n of [0,3,8,9,10,11,12,14,15,16,1,2,4.5]) {
   assert.throws(()=>t.update(defaults(),[1,2,n]))
   assert(thresholds('[touch]\ngpios=1,2,'+n).invalidPins)
 }
 assert.throws(()=>thresholds('[touch]\ngpios=1,2,7\ngpios=4,5,6'))
 assert.equal(sample('bk:touch,15,5,1,1,110,109,100,0,2,120,121,100,1,7,0,0,0,0')[2].gpio,7)
})
