#!/bin/bash
# only.sh VM 'name part' [times]: boot VM, run only the compat checks matching the name, print their lines
vm=$1 only=$2 n=${3:-1}; H=$(dirname "$0")/vm-helper.sh; APP=org.reactnative.webos.tests
vm_do() { local t=$1; shift; ( for kv in "$@"; do printf "%s='%s'\n" "${kv%%=*}" "${kv#*=}"; done; cat $H ) | timeout "$t" beanjar shell "$vm" -- sh -s 2>/dev/null; }
beanjar list | grep -qE "^$vm +Running" || beanjar start "$vm" >/dev/null 2>&1
until vm_do 30 ACTION=ready | grep -q ready; do sleep 15; done; sleep 45
for i in $(seq $n); do
  vm_do 60 ACTION=launch APP=$APP "PARAMS={\"test\":\"libraries\",\"only\":\"$only\"}" >/dev/null
  for j in $(seq 12); do sleep 10; vm_do 60 ACTION=log APP=$APP | grep -q "COMPAT SUMMARY" && break; done
  vm_do 60 ACTION=log APP=$APP | grep "COMPAT" | sed "s/^/$vm run $i: /"
  vm_do 30 ACTION=close APP=$APP
done
beanjar stop "$vm" >/dev/null 2>&1
