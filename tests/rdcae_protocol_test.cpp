// rdcae_protocol_test.cpp
//
// Regression coverage for Core Audio Engine play-load replies.

#include <stdio.h>

#include <rdcae.h>

namespace {
bool Check(const QString &reply,bool expected_valid,unsigned expected_serial,
	   bool expected_success)
{
  unsigned serial=0;
  bool success=false;
  bool valid=RDCae::parseLoadPlayReply(reply,&serial,&success);
  if(valid!=expected_valid) {
    return false;
  }
  return !valid||((serial==expected_serial)&&(success==expected_success));
}
}


int main()
{
  // Both positive and negative acknowledgements must retain their serial.
  if(!Check("LP 17 0 1 CUT001 +",true,17,true)||
     !Check("LP 18 0 1 CUT002 -",true,18,false)) {
    fprintf(stderr,"valid LP reply was not parsed correctly\n");
    return 1;
  }

  // A repeated acknowledgement remains identifiable; RDLogPlay suppresses
  // duplicate delivery by consuming the pending serial only once.
  if(!Check("LP 17 0 1 CUT001 +",true,17,true)) {
    fprintf(stderr,"duplicate LP reply lost its serial\n");
    return 1;
  }

  // Do not let malformed, incomplete or unrecognized replies alter state.
  if(!Check("LP 19 0 1 CUT003",false,0,false)||
     !Check("LP x 0 1 CUT003 +",false,0,false)||
     !Check("LP 19 0 1 CUT003 ?",false,0,false)||
     !Check("PY 19 0 1 CUT003 +",false,0,false)) {
    fprintf(stderr,"malformed LP reply was accepted\n");
    return 1;
  }
  return 0;
}
