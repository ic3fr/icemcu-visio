// ============================================================================
//  netjob.h  —  Lectures reseau dans une tache a part (coeur 0)
//
//  Les telechargements (HTTPS + JSON) prennent souvent plusieurs secondes :
//  faits dans loop(), ils figent l'ecran et le tactile. Ici, la boucle
//  principale poste un travail (une fonction), la tache l'execute, puis la
//  boucle recupere le resultat et met l'affichage a jour.
//
//  Les donnees partagees sont protegees par un verrou : la tache le tient
//  pendant tout le travail ; l'affichage periodique (chaque seconde) essaie
//  de le prendre sans attendre (netDataTryLock) et saute son tour sinon.
//  Les mises a jour d'affichage apres un travail se font tache au repos.
// ============================================================================
#pragma once
#include <Arduino.h>

typedef bool (*NetJobFn)();

void netJobsStart(uint32_t stackBytes = 12288);   // cree la tache (une fois)
bool netJobBusy();                                  // un travail en cours ou un resultat non lu
bool netJobPost(int id, NetJobFn fn);               // false si deja occupe
bool netJobTake(int& id, bool& ok);                 // un travail est termine : lequel, reussi ?

bool netDataTryLock();                              // affichage : sans attendre
void netDataUnlock();
