shader "Atmosphere/Sky" {
    program main {
        stages {
            vertex SM_6_6 "AtmosphereSky.hlsl" "VSMain"
            fragment SM_6_6 "AtmosphereSky.hlsl" "PSMain"
        }
    }
}

