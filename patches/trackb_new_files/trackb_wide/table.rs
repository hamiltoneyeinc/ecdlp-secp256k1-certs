/// Fixed 512-bit exact truth tables; unused rows are always zero.
#[derive(Clone,Copy,Debug,PartialEq,Eq,Hash)]
struct Table([u64;8]);
impl Table {
 fn low(x:u64)->Self{let mut v=[0;8];v[0]=x;Self(v)}
 fn bit(&self,row:usize)->u64{assert!(row<512);self.0[row/64]>>(row%64)&1}
 fn set(&mut self,row:usize,value:u64){assert!(row<512&&value<2);self.0[row/64]|=value<<(row%64);}
 fn mask(count:usize)->Self{
  let rows=1usize<<count;let mut t=Self::low(0);
  t.0[..rows/64].fill(u64::MAX);
  if rows<64{t.0[0]=(1u64<<rows)-1;}t
 }
 fn xor(self,other:Self)->Self{Self(std::array::from_fn(|i|self.0[i]^other.0[i]))}
 fn and(self,other:Self)->Self{Self(std::array::from_fn(|i|self.0[i]&other.0[i]))}
}
// Mask for the zero cofactor of a variable within one 64-row word.
const LOW:[u64;6]=[0x5555555555555555,0x3333333333333333,0x0f0f0f0f0f0f0f0f,
 0x00ff00ff00ff00ff,0x0000ffff0000ffff,0x00000000ffffffff];

impl Table {
 fn insert_axis(self,j:usize,n:usize)->Self{
  let mut t=Self::low(0);
  for i in 0..(2usize<<n).div_ceil(64){
   t.0[i]=if j<6{
    let mut x=(self.0[i/2]>>(32*(i%2)))&LOW[5];
    for k in (j..5).rev(){x=(x|(x<<(1<<k)))&LOW[k];}
    x|(x<<(1<<j))
   }else{let lo=(1<<(j-6))-1;self.0[(i&lo)|((i>>1)&!lo)]};
  }
  t
 }
 fn independent(self,j:usize,n:usize)->bool{
  let words=(1usize<<n).div_ceil(64);
  if j<6{return self.0[..words].iter().all(|&x|(x^(x>>(1<<j)))&LOW[j]==0);}
  let stride=1<<(j-6);
  (0..words).filter(|&i|i&stride==0).all(|i|self.0[i]==self.0[i|stride])
 }
 fn remove_axis(self,j:usize,n:usize)->Self{
  let mut t=Self::low(0);
  for i in 0..(1usize<<n).div_ceil(64){
   if j<6{
    let mut x=self.0[i]&LOW[j];
    for k in j..5{x=(x|(x>>(1<<k)))&LOW[k+1];}
    t.0[i/2]|=x<<(32*(i%2));
   }else{let s=1<<(j-6);if i&s==0{t.0[(i&(s-1))|((i>>1)&!(s-1))]=self.0[i];}}
  }
  t
 }
}
fn support_cap()->usize{9}

impl Truth {
 fn row_mask(count:usize)->Table{Table::mask(count)}
 fn constant(value:bool)->Self{Self{atoms:vec![],table:Table::low(value as u64)}}
 fn is_zero(&self)->bool{self.atoms.is_empty()&&self.table==Table::low(0)}
 fn is_one(&self)->bool{self.atoms.is_empty()&&self.table==Table::low(1)}
 fn complement(&self)->Self{Self{atoms:self.atoms.clone(),table:self.table.xor(Self::row_mask(self.atoms.len()))}}
 fn complements(&self,other:&Self)->bool{self.atoms==other.atoms&&self.table.xor(other.table)==Self::row_mask(self.atoms.len())}
 fn canonical(mut atoms:Vec<u64>,mut table:Table)->Self{
  assert!(atoms.len()<=SUPPORT_CAP);assert!(atoms.windows(2).all(|p|p[0]<p[1]));
  table=table.and(Self::row_mask(atoms.len()));let mut position=0;
  while position<atoms.len(){
   if !table.independent(position,atoms.len()){position+=1;continue;}
   table=table.remove_axis(position,atoms.len());atoms.remove(position);
  }Self{atoms,table}
 }
 fn expanded(&self,atoms:&[u64])->Table{
  let mut table=self.table;let mut n=self.atoms.len();
  for (i,atom) in atoms.iter().enumerate(){
   if self.atoms.binary_search(atom).is_err(){table=table.insert_axis(i,n);n+=1;}
  }
  table
 }
 fn combined(a:&Self,b:&Self,and:bool)->Option<Self>{
  let mut atoms=a.atoms.clone();atoms.extend(&b.atoms);atoms.sort_unstable();atoms.dedup();
  if atoms.len()>SUPPORT_CAP{return None;}
  let x=a.expanded(&atoms);let y=b.expanded(&atoms);
  Some(Self::canonical(atoms,if and{x.and(y)}else{x.xor(y)}))
 }
 fn value_in_union(&self,positions:&[usize],row:usize)->u64{let mut own=0;for(i,&j)in positions.iter().enumerate(){own|=((row>>j)&1)<<i;}self.table.bit(own)}
}

#[cfg(test)]
mod axis_tests {
 use super::*;

 #[test]
 fn each_axis_replicates_and_projects_the_scalar_rows() {
  for n in 0..SUPPORT_CAP {
   for axis in 0..=n {
    let low=(1usize<<axis)-1;
    for input_row in 0..1usize<<n {
     let mut input=Table::low(0);
     input.set(input_row,1);
     let expanded=input.insert_axis(axis,n);
     assert!(expanded.independent(axis,n+1));
     assert_eq!(expanded.remove_axis(axis,n+1),input);
     for row in 0..2usize<<n {
      let source=(row&low)|((row>>1)&!low);
      assert_eq!(expanded.bit(row),u64::from(source==input_row));
     }
     let mut essential=expanded;
     essential.0[0]^=1;
     assert!(!essential.independent(axis,n+1));
    }
   }
  }
 }
}
