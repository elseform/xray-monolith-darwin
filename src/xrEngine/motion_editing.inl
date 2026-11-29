void COMotion::CreateKey(float t, const Fvector& P, const Fvector& R)
{
    envs[ctPositionX]->InsertKey(t,P.x);
    envs[ctPositionY]->InsertKey(t,P.y);
    envs[ctPositionZ]->InsertKey(t,P.z);
    envs[ctRotationH]->InsertKey(t,R.y);
    envs[ctRotationP]->InsertKey(t,R.x);
    envs[ctRotationB]->InsertKey(t,R.z);
}
void COMotion::DeleteKey(float t)
{
    envs[ctPositionX]->DeleteKey(t);
    envs[ctPositionY]->DeleteKey(t);
    envs[ctPositionZ]->DeleteKey(t);
    envs[ctRotationH]->DeleteKey(t);
    envs[ctRotationP]->DeleteKey(t);
    envs[ctRotationB]->DeleteKey(t);
}
int COMotion::KeyCount()
{
    return envs[ctPositionX]->keys.size();
}
void COMotion::FindNearestKey(float t, float& mn, float& mx, float eps)
{
    KeyIt min_k;
    KeyIt max_k;
    envs[ctPositionX]->FindNearestKey(t, min_k, max_k, eps);
    mn = (min_k!=envs[ctPositionX]->keys.end())?(*min_k)->time:t;
    mx = (max_k!=envs[ctPositionX]->keys.end())?(*max_k)->time:t;
}
float COMotion::GetLength(float* mn, float* mx)
{
    float ln,len=0.f;
    for (int ch=0; ch<ctMaxChannel; ch++)
        if ((ln=envs[ch]->GetLength(mn,mx))>len) len=ln;
    return len;
}
BOOL COMotion::ScaleKeys(float from_time, float to_time, float scale_factor)
{
    BOOL bRes=TRUE;
    for (int ch=0; ch<ctMaxChannel; ch++)
        if (FALSE==(bRes=envs[ch]->ScaleKeys(from_time, to_time, scale_factor, 1.f/fFPS))) break;
    return bRes;
}
BOOL COMotion::NormalizeKeys(float from_time, float to_time, float speed)
{
    if (to_time<from_time) return FALSE;
    CEnvelope* E = Envelope(ctPositionX);
    float new_tm = 0;
    float t0 = E->keys.front()->time;
    FloatVec tms;
    tms.push_back (t0);
    for (KeyIt it=E->keys.begin()+1; it!=E->keys.end(); it++)
    {
        if ((*it)->time>from_time)
        {
            if ((*it)->time<to_time+EPS)
            {
                float dist = 0;
                Fvector PT,T,R;
                _Evaluate (t0, PT, R);
                for (float tm=t0+1.f/fFPS; tm<=(*it)->time; tm+=EPS_L)
                {
                    _Evaluate (tm, T, R);
                    dist += PT.distance_to(T);
                    PT.set (T);
                }
                new_tm += dist / speed;
                t0 = (*it)->time;
                tms.push_back (new_tm);
            }
            else
            {
                float dt = (*it)->time-t0;
                t0 = (*it)->time;
                new_tm +=dt;
                tms.push_back (new_tm);
    }
}
    }
    for (int ch = 0; ch < ctMaxChannel; ch++)
    {
        E = Envelope(EChannelType(ch));
        FloatIt f_it = tms.begin();
        VERIFY(tms.size()==E->keys.size());
        for (KeyIt k_it=E->keys.begin(); k_it!=E->keys.end(); k_it++,f_it++)
            (*k_it)->time = *f_it;
    }

    /*
     CEnvelope* E = Envelope();
     for (KeyIt it=E->keys.begin(); it!=E->keys.end(); it++){
     if (((*it)->time>from_time)&&((*it)->time<to_time)){
     for (float tm=from_time; tm<=to_time; tm+=1.f/fFPS){

     }
     }
     */
    return TRUE;
}
